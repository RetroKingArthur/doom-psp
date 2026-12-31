// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspShots.h"

#include "../Platform.h"

#include <pspkernel.h>
#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <vector>

extern "C" int knotewatch(volatile unsigned* counts, int on);

namespace psp::shots {

namespace {

// Pressed and let go within this: a tap (the system mutes at a second).
constexpr std::uint64_t kTapMicros = 650000;

// What the callback counts (presses, releases), seen uncached by both: it
// runs in an interrupt, in kernel mode, and reads nothing else of ours.
alignas(64) unsigned g_counts[16];
bool g_watched = false;

volatile unsigned* uncachedCounts()
{
    return reinterpret_cast<volatile unsigned*>(reinterpret_cast<std::uintptr_t>(g_counts) |
                                                0x40000000u);
}

unsigned g_seenDown = 0, g_seenUp = 0;
std::uint64_t g_downAt = 0;

// A shot: wanted (its memory had), copied, then saved by the thread.
enum class Stage
{
    Idle,
    Wanted,
    Saving,
};
volatile Stage g_stage = Stage::Idle;
// Frames shown before it is taken: one (those drawn since it was asked for
// leave out what should not be in it); another one asked for meanwhile.
int g_wait = 0;
volatile bool g_again = false;
std::uint32_t* g_pixels = nullptr;
SceUID g_thread = -1, g_go = -1;
// What came of it: the program's (request), the thread's (saved, written
// before `g_saved` is set, read once it is).
std::string g_news;
// The game shots are of now, and the one being saved's (taken as it was
// asked for).
std::string g_tag, g_shotTag;
char g_savedNews[48];
volatile bool g_saved = false;
int g_next = -1; // the next file's number

void say(const std::string& what)
{
    g_news = what;
}

} // namespace

std::string folder()
{
    // (The PSP Go's own memory too: where the game runs from.)
    const std::string& save = platform::fileSystem().saveDirectory();
    return save.substr(0, save.find('/') + 1) + "PICTURE/DOOM/";
}

namespace {

void put32(std::vector<unsigned char>& to, std::uint32_t v)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        to.push_back(static_cast<unsigned char>(v >> shift));
}

// A chunk: its length, type, data and CRC.
bool chunk(platform::File& file, const char* type, const unsigned char* data, std::size_t size)
{
    // (One write a chunk: its length, type, data and CRC together; three
    // small ones each were three Memory Stick writes.)
    std::vector<unsigned char> whole(size + 12);
    auto at = [&whole](std::size_t offset, std::uint32_t v) {
        for (int i = 0; i < 4; ++i)
            whole[offset + static_cast<std::size_t>(i)] =
                static_cast<unsigned char>(v >> (24 - 8 * i));
    };
    at(0, static_cast<std::uint32_t>(size));
    std::memcpy(whole.data() + 4, type, 4);
    if (size)
        std::memcpy(whole.data() + 8, data, size);
    uLong crc = crc32(0, reinterpret_cast<const Bytef*>(type), 4);
    crc = crc32(crc, data, static_cast<uInt>(size));
    at(size + 8, static_cast<std::uint32_t>(crc));
    return file.write(whole.data(), whole.size()) == whole.size();
}

// The picture as a PNG (RGB, a row at a time: little memory).
bool writePng(const std::string& path, const std::uint32_t* pixels)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Write);
    if (!file)
        return false;
    static const unsigned char kSignature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<unsigned char> header;
    put32(header, kWidth);
    put32(header, kHeight);
    header.insert(header.end(), {8, 2, 0, 0, 0}); // 8 bits, RGB
    if (file->write(kSignature, sizeof(kSignature)) != sizeof(kSignature) ||
        !chunk(*file, "IHDR", header.data(), header.size()))
        return false;
    z_stream z{};
    // (Small: 64 KB of memory for it. Level 1: a little bigger, a fraction
    // of the time; the thread runs while the game waits, little in a busy
    // view.)
    if (deflateInit2(&z, 1, Z_DEFLATED, 13, 6, Z_DEFAULT_STRATEGY) != Z_OK)
        return false;
    std::vector<unsigned char> row(1 + kWidth * 3), out(32 * 1024);
    bool ok = true;
    for (int y = 0; y <= kHeight && ok; ++y) {
        const bool last = y == kHeight;
        if (!last) {
            row[0] = 0; // (no filter)
            const std::uint32_t* from = pixels + static_cast<std::size_t>(y) * kStride;
            for (int x = 0; x < kWidth; ++x) {
                const std::uint32_t c = from[x]; // ABGR
                row[1 + x * 3] = static_cast<unsigned char>(c);
                row[2 + x * 3] = static_cast<unsigned char>(c >> 8);
                row[3 + x * 3] = static_cast<unsigned char>(c >> 16);
            }
            z.next_in = row.data();
            z.avail_in = static_cast<uInt>(row.size());
        }
        int result;
        do {
            z.next_out = out.data();
            z.avail_out = static_cast<uInt>(out.size());
            result = deflate(&z, last ? Z_FINISH : Z_NO_FLUSH);
            const std::size_t made = out.size() - z.avail_out;
            if (made && !chunk(*file, "IDAT", out.data(), made))
                ok = false;
        } while (ok && (z.avail_out == 0 || (last && result != Z_STREAM_END)));
    }
    deflateEnd(&z);
    return ok && chunk(*file, "IEND", nullptr, 0);
}

int saver(SceSize /*args*/, void* /*argp*/)
{
    for (;;) {
        sceKernelWaitSema(g_go, 1, nullptr);
        auto& files = platform::fileSystem();
        const std::string where = folder();
        if (g_next < 0) {
            // (Its numbers go on from the last there.)
            files.makeDirectory(where.substr(0, where.size() - 5));
            files.makeDirectory(where);
            g_next = 1;
            for (const std::string& name : files.list(where))
                if (name.size() == 12 && name.compare(0, 4, "DOOM") == 0)
                    g_next = std::max(g_next, std::atoi(name.c_str() + 4) + 1);
        }
        char name[16];
        std::snprintf(name, sizeof(name), "DOOM%04d", g_next);
        const std::uint64_t began = sceKernelGetSystemTimeWide();
        const bool ok = writePng(where + name + ".PNG", g_pixels);
        if (ok)
            ++g_next;
        if (ok && !g_shotTag.empty()) {
            // Its game, in the index beside them (read, the line added).
            std::string index;
            if (auto in = files.open(where + platform::kShotsIndex, platform::File::Mode::Read);
                in && in->size() > 0 && in->size() < (1 << 20)) {
                index.resize(static_cast<std::size_t>(in->size()));
                if (!in->readExact(index.data(), index.size()))
                    index.clear();
            }
            index += std::string(name) + ".PNG\t" + g_shotTag + "\n";
            if (auto out = files.open(where + platform::kShotsIndex, platform::File::Mode::Write))
                out->write(index.data(), index.size());
        } else
            files.remove(where + name + ".PNG");
        char line[96];
        std::snprintf(line, sizeof(line), "screenshot: %s%s.PNG %s in %u ms\n", where.c_str(), name,
                      ok ? "saved" : "NOT saved",
                      static_cast<unsigned>((sceKernelGetSystemTimeWide() - began) / 1000));
        platform::system().log(line);
        if (g_again) {
            // (Pressed again while it was saved: the next, in the same memory.)
            g_again = false;
            g_wait = 1;
            g_stage = Stage::Wanted;
            continue;
        }
        std::free(g_pixels);
        g_pixels = nullptr;
        std::snprintf(g_savedNews, sizeof(g_savedNews), "%s%s",
                      ok ? "SCREENSHOT SAVED: " : "THE SCREENSHOT WAS NOT SAVED", ok ? name : "");
        g_saved = true;
        g_stage = Stage::Idle;
    }
    return 0;
}

} // namespace

void watch()
{
    g_watched = knotewatch(uncachedCounts(), 1) == 0;
    g_seenDown = uncachedCounts()[0];
    g_seenUp = uncachedCounts()[1];
    platform::system().log(g_watched ? "screenshot: the sound button is watched\n"
                                     : "screenshot: the sound button cannot be watched here "
                                       "(no kernel bridge, or not this firmware's)\n");
}

void unwatch()
{
    if (g_watched)
        knotewatch(uncachedCounts(), 0);
    g_watched = false;
}

bool watched()
{
    return g_watched;
}

bool tapped()
{
    if (!g_watched)
        return false;
    const unsigned down = uncachedCounts()[0], up = uncachedCounts()[1];
    const std::uint64_t now = sceKernelGetSystemTimeWide();
    if (down != g_seenDown) {
        g_seenDown = down;
        g_downAt = now;
    }
    if (up == g_seenUp)
        return false;
    g_seenUp = up;
    // (Pressed and let go between two looks: a tap too.)
    return g_downAt != 0 && now - g_downAt < kTapMicros;
}

bool request()
{
    if (g_stage == Stage::Saving) {
        g_again = true; // (taken as soon as the last is saved)
        return true;
    }
    if (g_stage == Stage::Wanted)
        return true;
    if (g_thread < 0) {
        // (Below the game's thread, 0x20: it saves while the game waits.)
        g_go = sceKernelCreateSema("doom_shot", 0, 0, 1, nullptr);
        g_thread = sceKernelCreateThread("doom_shots", saver, 0x30, 32 * 1024, PSP_THREAD_ATTR_USER,
                                         nullptr);
        if (g_go < 0 || g_thread < 0 || sceKernelStartThread(g_thread, 0, nullptr) < 0) {
            g_thread = -1;
            say("THE SCREENSHOT WAS NOT SAVED");
            return false;
        }
    }
    g_pixels =
        static_cast<std::uint32_t*>(memalign(64, static_cast<std::size_t>(kStride) * kHeight * 4));
    if (!g_pixels) {
        say("NO MEMORY FOR A SCREENSHOT NOW");
        return false;
    }
    g_wait = 1;
    g_shotTag = g_tag;
    g_stage = Stage::Wanted;
    return true;
}

void setTag(const std::string& tag)
{
    g_tag = tag;
}

bool wanted()
{
    return g_stage == Stage::Wanted || g_again;
}

std::uint32_t* target()
{
    if (g_stage != Stage::Wanted)
        return nullptr;
    if (g_wait > 0) {
        --g_wait;
        return nullptr;
    }
    return g_pixels;
}

void captured()
{
    // (The GE wrote it past the cache.)
    sceKernelDcacheInvalidateRange(g_pixels, static_cast<unsigned>(kStride * kHeight * 4));
    g_stage = Stage::Saving;
    sceKernelSignalSema(g_go, 1);
}

void giveTime()
{
    constexpr unsigned kGiveMicros = 4000;
    if (g_stage == Stage::Saving)
        sceKernelDelayThread(kGiveMicros);
}

std::string news()
{
    std::string out;
    out.swap(g_news);
    if (out.empty() && g_saved) {
        out = g_savedNews;
        g_saved = false;
    }
    return out;
}

} // namespace psp::shots
