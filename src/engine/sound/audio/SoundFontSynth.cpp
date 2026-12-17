// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/SoundFontSynth.h"

#include "platform/Platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace {

// ---------------------------------------------------------------------------
// Memory: whole cache lines (the Media Engine writes the voices; a line
// shared with the main CPU's data could be written back over them), the
// size kept in a line before each block, for realloc.
// ---------------------------------------------------------------------------
constexpr std::size_t kLine = 64;
std::size_t g_allocated = 0; // (load(): what the font took)
void* g_largest = nullptr;   // (load(): its largest block, the samples)
std::size_t g_largestBytes = 0;
bool g_allocFailed = false; // (load(): memory was asked for and not given)

// The samples' block (one, nearly all of a SoundFont: allocated first, the
// only one this large) is not given back to the heap with its font: it is
// kept for the next font's samples, which fit in it or take a bigger one
// (this one given back first, for that one to take its place). (Freed, the
// place of a large block among the launcher's small ones takes them in, and
// a large font after no longer fits there: the next game's zone is cut by it
// again. It goes back when no font from a file is chosen: releaseKept.)
constexpr std::size_t kLarge = 256 * 1024;
unsigned char* g_kept = nullptr; // (the block, its line before included)
std::size_t g_keptBytes = 0;
bool g_keptInUse = false;

unsigned char* allocate(std::size_t bytes)
{
    return static_cast<unsigned char*>(
        ::operator new(bytes, std::align_val_t(kLine), std::nothrow));
}

void release(unsigned char* p)
{
    ::operator delete(p, std::align_val_t(kLine));
}

void* sfAlloc(std::size_t n)
{
    const std::size_t body = (n + kLine - 1) & ~(kLine - 1);
    unsigned char* p = nullptr;
    if (body >= kLarge && !g_keptInUse) {
        if (g_kept && g_keptBytes < body + kLine) {
            release(g_kept);
            g_kept = nullptr;
        }
        if (!g_kept) {
            g_kept = allocate(body + kLine);
            g_keptBytes = g_kept ? body + kLine : 0;
        }
        p = g_kept;
        g_keptInUse = p != nullptr;
    } else
        p = allocate(body + kLine);
    if (!p) {
        g_allocFailed = true;
        return nullptr;
    }
    *reinterpret_cast<std::size_t*>(p) = n;
    g_allocated += body + kLine;
    if (n > g_largestBytes) {
        g_largest = p + kLine;
        g_largestBytes = n;
    }
    return p + kLine;
}

// A SoundFont loaded in place (built in): its samples are its own memory,
// never freed here.
const unsigned char* g_inPlaceBegin = nullptr;
const unsigned char* g_inPlaceEnd = nullptr;

void sfFree(void* q)
{
    if (!q)
        return;
    const auto* c = static_cast<const unsigned char*>(q);
    if (c >= g_inPlaceBegin && c < g_inPlaceEnd)
        return;
    unsigned char* p = static_cast<unsigned char*>(q) - kLine;
    if (p == g_kept)
        g_keptInUse = false; // (kept: see g_kept)
    else
        release(p);
}

void* sfRealloc(void* q, std::size_t n)
{
    void* p = sfAlloc(n);
    if (p && q) {
        const std::size_t old =
            *reinterpret_cast<std::size_t*>(static_cast<unsigned char*>(q) - kLine);
        std::memcpy(p, q, std::min(old, n));
        sfFree(q);
    }
    return p;
}

// ---------------------------------------------------------------------------
// Maths of its own: the C library's set errno (memory of the main CPU's)
// and some are double precision, software on the PSP.
// ---------------------------------------------------------------------------
float sfExp2(float x)
{
    if (x < -126.0f)
        return 0.0f;
    if (x > 127.0f)
        x = 127.0f;
    int i = static_cast<int>(x);
    if (x < static_cast<float>(i))
        --i;
    const float f = x - static_cast<float>(i); // [0, 1)
    // 2^f, its series in ln 2 to the 7th power (1e-6).
    const float p =
        1.0f +
        f * (0.693147181f +
             f * (0.240226507f +
                  f * (0.0555041087f +
                       f * (0.00961812911f +
                            f * (0.00133335581f + f * (0.000154035304f + f * 0.0000152527f))))));
    union
    {
        std::uint32_t u;
        float v;
    } scale{static_cast<std::uint32_t>(i + 127) << 23};
    return p * scale.v;
}

float sfLog2(float x)
{
    if (x <= 0.0f)
        return -1000.0f;
    union
    {
        float v;
        std::uint32_t u;
    } b{x};
    const int e = static_cast<int>((b.u >> 23) & 0xff) - 127;
    b.u = (b.u & 0x7fffff) | 0x3f800000; // the mantissa, [1, 2)
    const float m = b.v;
    // ln m = 2 atanh t, t = (m - 1) / (m + 1) <= 1/3.
    const float t = (m - 1.0f) / (m + 1.0f);
    const float t2 = t * t;
    const float ln =
        2.0f * t * (1.0f + t2 * (1.0f / 3 + t2 * (1.0f / 5 + t2 * (1.0f / 7 + t2 * (1.0f / 9)))));
    return static_cast<float>(e) + ln * 1.44269504f;
}

float sfPow(float a, float b)
{
    return a <= 0.0f ? 0.0f : sfExp2(b * sfLog2(a));
}
float sfExp(float x)
{
    return sfExp2(x * 1.44269504f);
}
float sfLog(float x)
{
    return sfLog2(x) * 0.693147181f;
}
float sfLog10(float x)
{
    return sfLog2(x) * 0.301029996f;
}
float sfSqrt(float x)
{
#if defined(__GNUC__)
    return x <= 0.0f ? 0.0f : __builtin_sqrtf(x); // (the FPU's instruction, no errno)
#else
    return x <= 0.0f ? 0.0f : std::sqrt(x);
#endif
}
// tan for [0, pi/2): sin and cos by their series (the low-pass's corner).
float sfTan(float x)
{
    const float x2 = x * x;
    const float s =
        x * (1.0f -
             x2 / 6 * (1.0f - x2 / 20 * (1.0f - x2 / 42 * (1.0f - x2 / 72 * (1.0f - x2 / 110)))));
    const float c =
        1.0f - x2 / 2 * (1.0f - x2 / 12 * (1.0f - x2 / 30 * (1.0f - x2 / 56 * (1.0f - x2 / 90))));
    return c > 1e-6f ? s / c : 1e6f;
}

} // namespace

#define TSF_MALLOC  sfAlloc
#define TSF_REALLOC sfRealloc
#define TSF_FREE    sfFree
#define TSF_MEMCPY  std::memcpy
#define TSF_MEMSET  std::memset
#define TSF_POW     sfPow
#define TSF_POWF    sfPow
#define TSF_EXPF    sfExp
#define TSF_LOG     sfLog
#define TSF_TAN     sfTan
#define TSF_LOG10   sfLog10
#define TSF_SQRT    sfSqrt
#define TSF_SQRTF   sfSqrt

namespace {
// A SoundFont in memory, read as a stream; its samples left where they are.
struct MemoryStream
{
    const unsigned char* at;
    const unsigned char* end;
};
int memoryRead(void* data, void* ptr, unsigned int size)
{
    auto* m = static_cast<MemoryStream*>(data);
    if (static_cast<std::size_t>(m->end - m->at) < size)
        return 0;
    std::memcpy(ptr, m->at, size);
    m->at += size;
    return static_cast<int>(size);
}
int memorySkip(void* data, unsigned int count)
{
    auto* m = static_cast<MemoryStream*>(data);
    if (static_cast<std::size_t>(m->end - m->at) < count)
        return 0;
    m->at += count;
    return 1;
}
bool littleEndian()
{
    const std::uint16_t one = 1;
    unsigned char first = 0;
    std::memcpy(&first, &one, 1);
    return first == 1;
}

} // namespace

struct tsf_stream;
static bool sfSamplesInPlace(tsf_stream* stream, unsigned int bytes, short** samples);
#define TSF_SAMPLES_IN_PLACE(stream, bytes, samples) sfSamplesInPlace(stream, bytes, samples)

#define TSF_NO_STDIO
#define TSF_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "tsf.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// (In memory, 2-byte aligned, and the CPU's byte order the file's.)
static bool sfSamplesInPlace(tsf_stream* stream, unsigned int bytes, short** samples)
{
    if (stream->read != &memoryRead || !littleEndian())
        return false;
    auto* m = static_cast<MemoryStream*>(stream->data);
    if (static_cast<std::size_t>(m->end - m->at) < bytes ||
        reinterpret_cast<std::uintptr_t>(m->at) % 2 != 0)
        return false;
    *samples = reinterpret_cast<short*>(const_cast<unsigned char*>(m->at));
    m->at += bytes;
    return true;
}

namespace engine::audio {

namespace {

constexpr int kChannels = 16;
constexpr int kDrums = 9;

int readStream(void* data, void* ptr, unsigned int size)
{
    return static_cast<platform::File*>(data)->readExact(ptr, size) ? static_cast<int>(size) : 0;
}
int skipStream(void* data, unsigned int count)
{
    auto* file = static_cast<platform::File*>(data);
    return file->seek(static_cast<std::int64_t>(count), platform::File::Origin::Current) ? 1 : 0;
}

} // namespace

std::size_t SoundFontSynth::keptBytes()
{
    return g_kept ? g_keptBytes : 0;
}

void SoundFontSynth::releaseKept()
{
    if (!g_kept || g_keptInUse)
        return;
    release(g_kept);
    g_kept = nullptr;
    g_keptBytes = 0;
}

SoundFontSynth::~SoundFontSynth()
{
    if (font_)
        tsf_close(font_);
}

bool SoundFontSynth::load(platform::File& file, int sampleRate)
{
    tsf_stream stream{&file, &readStream, &skipStream};
    return loadFrom(&stream, sampleRate);
}

bool SoundFontSynth::loadInPlace(const void* data, std::size_t bytes, int sampleRate)
{
    const auto* begin = static_cast<const unsigned char*>(data);
    MemoryStream memory{begin, begin + bytes};
    g_inPlaceBegin = begin;
    g_inPlaceEnd = begin + bytes;
    tsf_stream stream{&memory, &memoryRead, &memorySkip};
    return loadFrom(&stream, sampleRate);
}

bool SoundFontSynth::loadFrom(tsf_stream* stream, int sampleRate)
{
    if (font_) {
        tsf_close(font_);
        font_ = nullptr;
        bytes_ = 0;
    }
    g_allocated = 0;
    g_largest = nullptr;
    g_largestBytes = 0;
    g_allocFailed = false;
    outOfMemory_ = false;
    tsf* font = tsf_load(stream);
    if (!font) {
        outOfMemory_ = g_allocFailed;
        return false;
    }
    tsf_set_output(font, TSF_STEREO_INTERLEAVED, sampleRate, 0.0f);
    // Everything it will need, now: voices and channels (from here on it
    // allocates nothing, as the Media Engine must not).
    if (!tsf_set_max_voices(font, kVoices) ||
        !tsf_channel_set_presetnumber(font, kChannels - 1, 0, 0)) {
        tsf_close(font);
        outOfMemory_ = g_allocFailed;
        return false;
    }
    font_ = font;
    bytes_ = g_allocated;
    samples_ = font->fontSamples;
    samplesBytes_ = samples_ == g_largest ? g_largestBytes : 0; // (in place: not ours)
    startSong();
    return true;
}

void SoundFontSynth::startSong()
{
    if (!font_)
        return;
    for (int c = 0; c < kChannels; ++c) {
        tsf_channel_midi_control(font_, c, 121, 0); // reset controllers
        tsf_channel_set_bank_preset(font_, c, c == kDrums ? 128 : 0, 0);
        tsf_channel_set_pitchrange(font_, c, 2.0f);
    }
}

void SoundFontSynth::releaseAll()
{
    if (!font_)
        return;
    for (int c = 0; c < kChannels; ++c)
        tsf_channel_note_off_all(font_, c);
}

int SoundFontSynth::activeVoices() const
{
    return font_ ? tsf_active_voice_count(font_) : 0;
}

void SoundFontSynth::setMusicVolume(int volume)
{
    // About as loud as the OPL chip (E1M1 at the same volume on both): a
    // SoundFont's General MIDI levels are made for full scale.
    constexpr float kLevel = 0.37f;
    const float v = static_cast<float>(std::clamp(volume, 0, 15)) / 15.0f;
    gain_ = v * v * kLevel;
}

void SoundFontSynth::noteOn(int channel, int key, int velocity)
{
    if (font_)
        tsf_channel_note_on(font_, channel, key, static_cast<float>(velocity) / 127.0f);
}

void SoundFontSynth::noteOff(int channel, int key)
{
    if (font_)
        tsf_channel_note_off(font_, channel, key);
}

void SoundFontSynth::programChange(int channel, int program)
{
    if (font_)
        tsf_channel_set_presetnumber(font_, channel, program & 127, channel == kDrums);
}

void SoundFontSynth::pitchBend(int channel, int value14)
{
    if (font_)
        tsf_channel_set_pitchwheel(font_, channel, value14 & 0x3fff);
}

// Every controller TinySoundFont knows: volume, expression, pan, sustain,
// bank, the pitch bend range (RPN 0), all sounds and notes off, reset.
void SoundFontSynth::controller(int channel, int number, int value)
{
    if (font_)
        tsf_channel_midi_control(font_, channel, number & 127, value & 127);
}

void SoundFontSynth::render(std::int16_t* out, std::size_t frames)
{
    if (!font_) {
        std::fill(out, out + frames * 2, std::int16_t{0});
        return;
    }
    const float scale = gain_ * 32767.0f;
    while (frames > 0) {
        const auto n = static_cast<int>(std::min<std::size_t>(frames, kChunk));
        tsf_render_float(font_, mix_, n, 0);
        for (int i = 0; i < n * 2; ++i) {
            const float v = mix_[i] * scale;
            out[i] = static_cast<std::int16_t>(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
        }
        out += n * 2;
        frames -= static_cast<std::size_t>(n);
    }
}

} // namespace engine::audio
