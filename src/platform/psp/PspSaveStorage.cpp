// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspSaveStorage.h"

#include "GuContext.h"
#include "PspDialogs.h"
#include "PspPng.h"

#include <pspsysmem.h>
#include <psputility.h>
#include <zlib.h>

#include <cstdio>
#include <cstring>
#include <new>

namespace psp {

namespace {

// Identifies this program's saves. The save directory is gameName +
// saveName; the saveName starts with the game's id.
constexpr char kGameName[] = "DOOMPSP00";
constexpr char kDataFile[] = "DATA.BIN";
// The key the saves are encrypted with. The real PSP (firmware 2.00 on,
// this request's size) refuses a save without one, SAVE_PARAM 0x80110388;
// the emulator takes it. Never to change: the saves made need it.
constexpr char kSaveKey[16] = {'D', 'O', 'O', 'M', 'P', 'S', 'P', 'S',
                               'A', 'V', 'E', 'K', 'E', 'Y', '0', '1'};

// Largest save (kept in the program's image, below: not more than
// needed). Saves come packed (the engine's, version 9): the biggest of
// the maps tried, Legacy of Rust's MAP13, is ~0.3 MiB.
constexpr std::size_t kMaxSaveSize = 512 * 1024;
// Largest save unpacked: more is a broken one.
constexpr std::uint32_t kMaxUnpackedSize = 16 * 1024 * 1024;
// A save packed here (one build, before the engine packed them) starts
// with this and its unpacked size (little-endian); read still.
constexpr std::uint8_t kPackedMagic[4] = {0xFF, 'D', 'P', 'Z'};
constexpr std::size_t kPackedHeader = 8;
constexpr int kWindowBits = 12;
// Room for the save's icon and background (PNGs; ~24 and ~56 KiB; a
// bigger one is left out).
constexpr std::size_t kMaxIconSize = 64 * 1024;
constexpr std::size_t kMaxBackgroundSize = 128 * 1024;

// What the utility is given: low memory (below 0x0A000000, the
// PSP-1000's; the heap and the stacks reach above it with MEMSIZE 1, where
// the system's own code may not expect a game's). 705 KB: with memory to
// spare, taken at start (keepMemory: the heap's start, low) and kept; on a
// PSP-1000's 32 MB (all of it low), taken for each save, load or delete and
// given back, the zone the larger for it.
struct LowMemory
{
    alignas(64) SceUtilitySavedataParam param;
    alignas(64) std::uint8_t data[kMaxSaveSize];
    alignas(64) std::uint8_t icon[kMaxIconSize];
    alignas(64) std::uint8_t background[kMaxBackgroundSize];
};
LowMemory* g_kept = nullptr;

// The buffer for one operation: the kept one, or one taken now; null when
// there is no memory for it (said in the log).
class LowBuffer
{
public:
    LowBuffer() : low_(g_kept ? g_kept : new (std::nothrow) LowMemory)
    {
        if (!low_)
            platform::system().log("PspSaveStorage: no memory for the save's buffer\n");
    }
    ~LowBuffer()
    {
        if (low_ != g_kept)
            delete low_;
    }
    LowBuffer(const LowBuffer&) = delete;
    LowBuffer& operator=(const LowBuffer&) = delete;
    LowMemory* operator->() const { return low_; }
    explicit operator bool() const { return low_ != nullptr; }

private:
    LowMemory* low_;
};

void prepare(SceUtilitySavedataParam& p, PspUtilitySavedataMode mode, const std::string& game,
             int slot)
{
    std::memset(&p, 0, sizeof(p));
    initDialogCommon(p.base, sizeof(p));
    p.mode = mode;
    std::strncpy(p.gameName, kGameName, sizeof(p.gameName) - 1);
    std::snprintf(p.saveName, sizeof(p.saveName), "%.12sSLOT%d", game.c_str(), slot);
    std::strncpy(p.fileName, kDataFile, sizeof(p.fileName) - 1);
    p.overwrite = 1;
    p.focus = PSP_UTILITY_SAVEDATA_FOCUS_LATEST;
    std::memcpy(p.key, kSaveKey, sizeof(p.key));
}

// The save stored into data (one packed here: unpacked).
bool unpack(const std::uint8_t* in, std::size_t size, std::vector<std::uint8_t>& data)
{
    if (size < kPackedHeader || std::memcmp(in, kPackedMagic, sizeof(kPackedMagic)) != 0) {
        data.assign(in, in + size);
        return true;
    }
    std::uint32_t unpacked = 0;
    for (int i = 0; i < 4; ++i)
        unpacked |= static_cast<std::uint32_t>(in[4 + i]) << (8 * i);
    if (unpacked == 0 || unpacked > kMaxUnpackedSize)
        return false;
    data.resize(unpacked);
    z_stream z{};
    if (inflateInit2(&z, kWindowBits) != Z_OK)
        return false;
    z.next_in = const_cast<Bytef*>(in + kPackedHeader);
    z.avail_in = static_cast<uInt>(size - kPackedHeader);
    z.next_out = data.data();
    z.avail_out = unpacked;
    const int result = inflate(&z, Z_FINISH);
    const bool whole = result == Z_STREAM_END && z.total_out == unpacked;
    inflateEnd(&z);
    if (!whole)
        data.clear();
    return whole;
}

// Runs the utility to completion; returns its result code (0 = success).
// A failure goes in the log with what was asked and the memory free (the
// real PSP's utility needs memory and checks what the emulator does not).
int run(SceUtilitySavedataParam& p)
{
    auto report = [&p](const char* step, int code) {
        char line[256];
        std::snprintf(
            line, sizeof(line),
            "PspSaveStorage: %s %s%s: %s failed (0x%08x): request %u, key %s, sdk 0x%08x, at %p, "
            "data at %p, %u bytes, icon %u, background %u; memory free %u KiB (largest %u KiB)\n",
            p.mode == PSP_UTILITY_SAVEDATA_AUTOSAVE ? "saving" : "loading", p.gameName, p.saveName,
            step, static_cast<unsigned>(code), static_cast<unsigned>(p.base.size),
            p.key[0] ? "set" : "none", static_cast<unsigned>(sceKernelGetCompiledSdkVersion()),
            static_cast<void*>(&p), p.dataBuf, static_cast<unsigned>(p.dataSize),
            static_cast<unsigned>(p.icon0FileData.size), static_cast<unsigned>(p.pic1FileData.size),
            static_cast<unsigned>(sceKernelTotalFreeMemSize() / 1024),
            static_cast<unsigned>(sceKernelMaxFreeMemSize() / 1024));
        platform::system().log(line);
    };
    const int started = sceUtilitySavedataInitStart(&p);
    if (started < 0) {
        report("start", started);
        return started;
    }
    GuContext::instance().runModal([] {
        switch (sceUtilitySavedataGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE:
            sceUtilitySavedataUpdate(1);
            break;
        case PSP_UTILITY_DIALOG_QUIT:
            sceUtilitySavedataShutdownStart();
            break;
        case PSP_UTILITY_DIALOG_NONE:
            return false;
        default:
            break;
        }
        return true;
    });
    // (Loading an empty slot fails too: not worth a line.)
    if (p.base.result != 0 && p.mode == PSP_UTILITY_SAVEDATA_AUTOSAVE)
        report("save", p.base.result);
    return p.base.result;
}

} // namespace

void PspSaveStorage::setGame(const std::string& id, const std::string& title)
{
    gameId_ = id;
    gameTitle_ = title.empty() ? "DOOM" : title;
}

void PspSaveStorage::keepMemory(bool spare)
{
    if (spare && !g_kept)
        g_kept = new (std::nothrow) LowMemory;
}

bool PspSaveStorage::write(int slot, const std::vector<std::uint8_t>& data, const Labels& labels)
{
    if (data.size() > kMaxSaveSize) {
        char line[128];
        std::snprintf(line, sizeof(line), "PspSaveStorage: a save of %u bytes does not fit\n",
                      static_cast<unsigned>(data.size()));
        platform::system().log(line);
        return false;
    }
    const LowBuffer low;
    if (!low)
        return false;
    SceUtilitySavedataParam& p = low->param;
    prepare(p, PSP_UTILITY_SAVEDATA_AUTOSAVE, gameId_, slot);
    std::memcpy(low->data, data.data(), data.size());
    p.dataBuf = low->data;
    p.dataBufSize = static_cast<SceSize>(data.size());
    p.dataSize = static_cast<SceSize>(data.size());
    std::strncpy(p.sfoParam.title, gameTitle_.c_str(), sizeof(p.sfoParam.title) - 1);
    std::strncpy(p.sfoParam.savedataTitle, labels.title.c_str(),
                 sizeof(p.sfoParam.savedataTitle) - 1);
    std::strncpy(p.sfoParam.detail, labels.detail.c_str(), sizeof(p.sfoParam.detail) - 1);
    p.sfoParam.parentalLevel = 1; // (for everyone, as the SDK's sample)
    // The XMB's icon and background for the save: the game's title screen.
    // (Made once a game. Short of memory, the save goes without them.)
    if (icon_.empty() && labels.picture && !labels.picture->empty()) {
        const std::uint8_t* rgb = labels.picture->data();
        const int w = labels.pictureWidth;
        const int h = labels.pictureHeight;
        try {
            icon_ = fitPng(rgb, w, h, 144, 80);
            background_ = fitPng(rgb, w, h, 480, 272);
        } catch (const std::bad_alloc&) {
            icon_.clear();
            background_.clear();
            platform::system().log("PspSaveStorage: no memory for the save's pictures\n");
        }
    }
    if (!icon_.empty() && icon_.size() <= kMaxIconSize) {
        std::memcpy(low->icon, icon_.data(), icon_.size());
        p.icon0FileData.buf = low->icon;
        p.icon0FileData.bufSize = p.icon0FileData.size = static_cast<SceSize>(icon_.size());
    }
    if (!background_.empty() && background_.size() <= kMaxBackgroundSize) {
        std::memcpy(low->background, background_.data(), background_.size());
        p.pic1FileData.buf = low->background;
        p.pic1FileData.bufSize = p.pic1FileData.size = static_cast<SceSize>(background_.size());
    }
    return run(p) == 0;
}

bool PspSaveStorage::read(int slot, std::vector<std::uint8_t>& data)
{
    data.clear();
    const LowBuffer low;
    if (!low)
        return false;
    SceUtilitySavedataParam& p = low->param;
    prepare(p, PSP_UTILITY_SAVEDATA_AUTOLOAD, gameId_, slot);
    p.dataBuf = low->data;
    p.dataBufSize = static_cast<SceSize>(kMaxSaveSize);
    int result = run(p);
    // (A save made before the key, in the emulator: read again without it.)
    constexpr int kDataBroken = static_cast<int>(0x80110306);
    constexpr int kLoadParam = static_cast<int>(0x80110308);
    if (result == kDataBroken || result == kLoadParam) {
        prepare(p, PSP_UTILITY_SAVEDATA_AUTOLOAD, gameId_, slot);
        std::memset(p.key, 0, sizeof(p.key));
        p.dataBuf = low->data;
        p.dataBufSize = static_cast<SceSize>(kMaxSaveSize);
        result = run(p);
    }
    if (result != 0 || p.dataSize == 0 || p.dataSize > kMaxSaveSize)
        return false;
    return unpack(low->data, p.dataSize, data);
}

bool PspSaveStorage::remove(int slot)
{
    // The utility's own delete, without a dialog (its save folder gone).
    const LowBuffer low;
    if (!low)
        return false;
    SceUtilitySavedataParam& p = low->param;
    prepare(p, static_cast<PspUtilitySavedataMode>(SCE_UTILITY_SAVEDATA_AUTODELETE), gameId_, slot);
    const int result = run(p);
    // (No save there: empty, as asked.)
    constexpr int kNoSave = static_cast<int>(0x80110347);
    if (result != 0 && result != kNoSave) {
        char line[96];
        std::snprintf(line, sizeof(line), "PspSaveStorage: slot %d not deleted (0x%08x)\n", slot,
                      static_cast<unsigned>(result));
        platform::system().log(line);
    }
    return result == 0 || result == kNoSave;
}

} // namespace psp
