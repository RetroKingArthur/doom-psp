// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/MusicPlayer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace engine::audio {

namespace {

// ---------------------------------------------------------------------------
// GENMIDI instrument bank
// ---------------------------------------------------------------------------

constexpr std::size_t kGenmidiHeader = 8; // "#OPL_II#"
constexpr std::size_t kInstrumentSize = 36;
constexpr int kInstrumentCount = 175; // 128 melodic + 47 percussion
constexpr int kPercussionFirst = 35;  // GM note of instrument 128
constexpr int kPercussionLast = 81;

constexpr std::uint16_t kFlagFixedPitch = 0x0001;
constexpr std::uint16_t kFlagDoubleVoice = 0x0004;

struct OperatorPatch
{
    std::uint8_t characteristic; // reg 0x20: AM VIB EGT KSR MULT
    std::uint8_t attackDecay;    // reg 0x60
    std::uint8_t sustainRelease; // reg 0x80
    std::uint8_t waveform;       // reg 0xE0
    std::uint8_t ksl;            // reg 0x40 bits 6-7
    std::uint8_t level;          // reg 0x40 bits 0-5 (total level)
};

struct VoicePatch
{
    OperatorPatch modulator;
    std::uint8_t feedback; // reg 0xC0: FB(1-3) CNT(0)
    OperatorPatch carrier;
    std::int16_t baseNoteOffset;
};

struct Instrument
{
    std::uint16_t flags = 0;
    std::uint8_t fineTuning = 128;
    std::uint8_t fixedNote = 0;
    VoicePatch voices[2]{};
};

OperatorPatch parseOperator(const std::uint8_t* p)
{
    return {p[0], p[1], p[2], p[3], p[4], p[5]};
}

Instrument parseInstrument(const std::uint8_t* p)
{
    Instrument ins;
    ins.flags = static_cast<std::uint16_t>(p[0] | (p[1] << 8));
    ins.fineTuning = p[2];
    ins.fixedNote = p[3];
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* vp = p + 4 + v * 16;
        VoicePatch& voice = ins.voices[v];
        voice.modulator = parseOperator(vp);
        voice.feedback = vp[6];
        voice.carrier = parseOperator(vp + 7);
        voice.baseNoteOffset = static_cast<std::int16_t>(vp[14] | (vp[15] << 8));
    }
    return ins;
}

// ---------------------------------------------------------------------------
// Synthesis tables
// ---------------------------------------------------------------------------

constexpr int kSineSize = 1024;
constexpr float kDbStep = 0.1875f;  // OPL envelope resolution
constexpr int kAmpTableSize = 1024; // covers 0..192 dB
constexpr float kSilentDb = 96.0f;

struct Tables
{
    // OPL2 waveforms 0-3 (sine, half sine, absolute sine, quarter pulses),
    // one table each so the inner loop is a lookup without branches.
    std::array<std::array<float, kSineSize>, 4> waves{};
    std::array<float, kAmpTableSize> dbToAmp{};

    Tables()
    {
        for (int i = 0; i < kSineSize; ++i) {
            const float sine = std::sin(2.0f * 3.14159265f * i / kSineSize);
            waves[0][i] = sine;
            waves[1][i] = sine > 0.0f ? sine : 0.0f;
            waves[2][i] = std::fabs(sine);
            waves[3][i] = (i & (kSineSize / 4)) ? 0.0f : std::fabs(sine);
        }
        for (int i = 0; i < kAmpTableSize; ++i) {
            const float db = i * kDbStep;
            dbToAmp[i] = db >= kSilentDb ? 0.0f : std::pow(10.0f, -db / 20.0f);
        }
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

inline float ampFromDb(float db)
{
    const int i = static_cast<int>(db * (1.0f / kDbStep));
    return i >= kAmpTableSize ? 0.0f : tables().dbToAmp[i < 0 ? 0 : i];
}

// Sine of a phase in cycles [0, 1) (for the LFOs).
inline float sineCycles(float phase)
{
    return tables().waves[0][static_cast<int>(phase * kSineSize) & (kSineSize - 1)];
}

// Phase is a 32-bit fraction of a cycle, so it wraps by itself; the top
// kSineBits bits index the waveform tables.
constexpr int kSineBits = 10;
static_assert(1 << kSineBits == kSineSize, "kSineBits must match kSineSize");
constexpr float kPhaseScale = 4294967296.0f; // 2^32

// 2x upsampling from the synthesis rate to the output rate: a halfband
// interpolation filter. Even output samples are the input samples (delayed);
// odd ones are interpolated from kHalfbandTaps neighbours with a windowed
// sinc, which suppresses the mirror images above the synthesis Nyquist
// frequency that linear interpolation leaves (heard as hiss).
constexpr int kHalfbandTaps = 8;

struct Halfband
{
    float coef[kHalfbandTaps]{};

    Halfband()
    {
        float sum = 0.0f;
        for (int k = 0; k < kHalfbandTaps; ++k) {
            // Distance of tap k from the midpoint between the centre taps.
            constexpr int kHalf = kHalfbandTaps / 2;
            const float x = static_cast<float>(k - kHalf) + 0.5f;
            const float sinc = std::sin(3.14159265f * x) / (3.14159265f * x);
            const float window = 0.5f + 0.5f * std::cos(3.14159265f * x /
                                                        (static_cast<float>(kHalf) + 0.5f)); // Hann
            coef[k] = sinc * window;
            sum += coef[k];
        }
        for (float& c : coef)
            c /= sum; // unity gain at DC
    }
};

const Halfband& halfband()
{
    static const Halfband h;
    return h;
}

// Envelopes, tremolo, vibrato and gains are updated every kControlSamples
// samples (an OPL also steps its envelopes coarsely); the amplitude is
// ramped linearly in between.
constexpr int kControlSamples = 16;

// Frequency multipliers for MULT 0-15.
constexpr float kMultiplier[16] = {0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15};

// Envelope timings from the YMF262 data sheet (KSR offset ignored):
// attack 0 -> full, and decay/release 0 -> -96 dB, for rate 1; each rate
// step halves the time.
constexpr float kAttackMsRate1 = 2826.24f;
constexpr float kDecayMsRate1 = 39280.64f;

// ---------------------------------------------------------------------------
// FM operator
// ---------------------------------------------------------------------------

struct Operator
{
    enum class Stage
    {
        Off,
        Attack,
        Decay,
        Sustain,
        Release
    };

    Stage stage = Stage::Off;
    std::uint32_t phase = 0;    // fraction of a cycle (2^32 = one cycle)
    std::uint32_t phaseInc = 0; // per sample
    float multiplier = 1.0f;
    float envDb = kSilentDb;      // current envelope attenuation
    float levelDb = 0.0f;         // total level + key scaling
    float attackCoef = 0.0f;      // fraction of remaining attenuation removed per sample
    float attackKeepBlock = 1.0f; // (1 - attackCoef)^kControlSamples
    float decayDb = 0.0f;         // dB per sample
    float releaseDb = 0.0f;
    float sustainDb = 0.0f;
    bool sustained = false; // EGT: hold at sustain level until key off
    bool tremolo = false;
    bool vibrato = false;
    int wave = 0;

    // Per block (beginBlock): amplitude ramp, phase step and waveform.
    float amp = 0.0f;
    float ampStep = 0.0f;
    std::uint32_t inc = 0;
    const float* table = nullptr;

    void configure(const OperatorPatch& p, int note, float sampleRate)
    {
        multiplier = kMultiplier[p.characteristic & 0x0f];
        sustained = (p.characteristic & 0x20) != 0;
        vibrato = (p.characteristic & 0x40) != 0;
        tremolo = (p.characteristic & 0x80) != 0;
        wave = p.waveform & 3;

        const int ar = p.attackDecay >> 4;
        const int dr = p.attackDecay & 0x0f;
        const int sl = p.sustainRelease >> 4;
        const int rr = p.sustainRelease & 0x0f;

        auto samplesFor = [sampleRate](float msRate1, int rate) {
            return msRate1 / static_cast<float>(1 << (rate - 1)) * 0.001f * sampleRate;
        };
        if (ar == 0)
            attackCoef = 0.0f;
        else if (ar == 15)
            attackCoef = 1.0f;
        else
            attackCoef = 1.0f - std::exp(std::log(1.0f / 97.0f) /
                                         std::max(1.0f, samplesFor(kAttackMsRate1, ar)));
        attackKeepBlock = std::pow(1.0f - attackCoef, static_cast<float>(kControlSamples));
        decayDb = dr ? kSilentDb / std::max(1.0f, samplesFor(kDecayMsRate1, dr)) : 0.0f;
        releaseDb = rr ? kSilentDb / std::max(1.0f, samplesFor(kDecayMsRate1, rr)) : 0.0f;
        sustainDb = sl == 15 ? 93.0f : sl * 3.0f;

        // Total level (0.75 dB steps) plus key-scale level by octave.
        static constexpr float kKslDbPerOctave[4] = {0.0f, 1.5f, 3.0f, 6.0f};
        const int octave = std::max(0, note / 12 - 4);
        levelDb = (p.level & 0x3f) * 0.75f + kKslDbPerOctave[(p.ksl >> 6) & 3] * octave;
    }

    void keyOn()
    {
        stage = Stage::Attack;
        phase = 0;
        if (attackCoef >= 1.0f)
            envDb = 0.0f;
    }

    void keyOff()
    {
        if (stage != Stage::Off)
            stage = Stage::Release;
    }

    void setFrequency(float hz, float sampleRate)
    {
        const float cycles = std::clamp(hz * multiplier / sampleRate, 0.0f, 0.49f);
        phaseInc = static_cast<std::uint32_t>(cycles * kPhaseScale);
    }

    // Advances the envelope by n samples (closed form of the per-sample
    // rules) and sets up the amplitude ramp and phase step for the block.
    void beginBlock(int n, float vibratoMul, float tremoloDb, const Tables& t)
    {
        const auto samples = static_cast<float>(n);
        switch (stage) {
        case Stage::Off:
            break;
        case Stage::Attack:
            // Per sample: env -= (env + 1) * coef, i.e. (env + 1) *= 1 - coef.
            if (attackCoef >= 1.0f) {
                envDb = 0.0f;
            } else {
                // Short blocks (at score events): repeated multiplication
                // rather than pow(), which keeps the C library out of the
                // code the Media Engine runs.
                float keep = attackKeepBlock;
                if (n != kControlSamples) {
                    keep = 1.0f;
                    for (int i = 0; i < n; ++i)
                        keep *= 1.0f - attackCoef;
                }
                envDb = (envDb + 1.0f) * keep - 1.0f;
            }
            if (envDb <= 0.0f) {
                envDb = 0.0f;
                stage = Stage::Decay;
            }
            break;
        case Stage::Decay:
            envDb += decayDb * samples;
            if (envDb >= sustainDb) {
                envDb = sustainDb;
                stage = Stage::Sustain;
            }
            break;
        case Stage::Sustain:
            // Non-sustaining (percussive) sounds keep decaying.
            if (!sustained)
                envDb += releaseDb * samples;
            break;
        case Stage::Release:
            envDb += releaseDb * samples;
            break;
        }
        if (envDb >= kSilentDb) {
            envDb = kSilentDb;
            if (stage == Stage::Release || stage == Stage::Sustain)
                stage = Stage::Off;
        }

        const float target =
            stage == Stage::Off ? 0.0f : ampFromDb(envDb + levelDb + (tremolo ? tremoloDb : 0.0f));
        ampStep = (target - amp) / samples;
        inc = vibrato ? static_cast<std::uint32_t>(static_cast<float>(phaseInc) * vibratoMul)
                      : phaseInc;
        table = t.waves[wave].data();
    }

    // One sample, with the phase offset by `pm` table steps.
    float sample(int pm)
    {
        const float s = table[((phase >> (32 - kSineBits)) + pm) & (kSineSize - 1)] * amp;
        amp += ampStep;
        phase += inc;
        return s;
    }
};

// ---------------------------------------------------------------------------
// Voices and channels
// ---------------------------------------------------------------------------

constexpr int kVoices = 18; // twice an OPL2: no audible stealing
constexpr int kChannels = 16;
constexpr int kPercussionChannel = 9; // MIDI numbering; MUS 15 is mapped here

// Phase modulation depth of a full-scale modulator (cycles).
constexpr float kModulationDepth = 2.0f;

struct Voice
{
    bool active = false;
    int channel = 0;
    int key = 0;                 // MUS note that started it (note-off match)
    float noteWithOffset = 0.0f; // after fixed note / base offset / detune
    bool released = false;
    unsigned age = 0;

    Operator mod;
    Operator car;
    bool additive = false;
    float feedbackScale = 0.0f;
    float fb[2] = {0.0f, 0.0f};
    float velocity = 1.0f; // note volume 0..1

    bool finished() const
    {
        return car.stage == Operator::Stage::Off &&
               (!additive || mod.stage == Operator::Stage::Off);
    }
};

struct Channel
{
    int instrument = 0;
    int volume = 100;
    int pan = 64;
    int bend = 8192; // 14-bit, 8192 = centre, +-2 semitones
};

float noteToHz(float note)
{
    return 440.0f * std::pow(2.0f, (note - 69.0f) / 12.0f);
}

// ---------------------------------------------------------------------------
// Score conversion: MUS and Standard MIDI File -> timestamped events
// ---------------------------------------------------------------------------

enum class EventKind : std::uint8_t
{
    NoteOn,
    NoteOff,
    Program,
    Volume,
    Pan,
    Bend,
    AllSoundOff,
    AllNotesOff,
    ResetControllers,
    End
};

struct Event
{
    std::uint32_t sample; // synth-rate sample time from song start
    EventKind kind;
    std::uint8_t channel; // MIDI numbering (percussion = 9)
    std::uint8_t a, b;
};

class ByteReader
{
public:
    ByteReader(const std::uint8_t* data, std::size_t size) : p_(data), end_(data + size) {}
    bool done() const { return p_ >= end_; }
    std::uint8_t u8() { return p_ < end_ ? *p_++ : 0; }
    std::uint32_t be(int bytes)
    {
        std::uint32_t v = 0;
        while (bytes--)
            v = (v << 8) | u8();
        return v;
    }
    std::uint32_t varLen()
    {
        std::uint32_t v = 0;
        std::uint8_t b;
        int guard = 0;
        do {
            b = u8();
            v = (v << 7) | (b & 0x7f);
        } while ((b & 0x80) && ++guard < 5);
        return v;
    }
    void skip(std::size_t n) { p_ = (n > static_cast<std::size_t>(end_ - p_)) ? end_ : p_ + n; }
    const std::uint8_t* ptr() const { return p_; }

private:
    const std::uint8_t* p_;
    const std::uint8_t* end_;
};

// MUS: 140 ticks per second; channel 15 is percussion.
bool convertMus(const std::uint8_t* data, std::size_t length, float synthRate,
                std::vector<Event>& out)
{
    if (length < 16 || std::memcmp(data, "MUS\x1a", 4) != 0)
        return false;
    const std::size_t scoreLen = data[4] | (data[5] << 8);
    const std::size_t scoreStart = data[6] | (data[7] << 8);
    if (scoreStart >= length)
        return false;

    ByteReader r(data + scoreStart, std::min(scoreLen, length - scoreStart));
    const double samplesPerTick = synthRate / 140.0;
    std::uint32_t tick = 0;
    std::uint8_t lastVelocity[16];
    std::fill(std::begin(lastVelocity), std::end(lastVelocity), std::uint8_t{127});

    auto mapChannel = [](int ch) {
        return static_cast<std::uint8_t>(ch == 15 ? 9 : ch == 9 ? 15 : ch);
    };

    while (!r.done()) {
        const std::uint8_t desc = r.u8();
        const int musCh = desc & 15;
        const std::uint8_t ch = mapChannel(musCh);
        const auto at = static_cast<std::uint32_t>(tick * samplesPerTick);
        bool end = false;

        switch ((desc >> 4) & 7) {
        case 0:
            out.push_back({at, EventKind::NoteOff, ch, static_cast<std::uint8_t>(r.u8() & 127), 0});
            break;
        case 1: {
            const std::uint8_t b = r.u8();
            if (b & 0x80)
                lastVelocity[musCh] = r.u8() & 127;
            out.push_back({at, EventKind::NoteOn, ch, static_cast<std::uint8_t>(b & 127),
                           std::max<std::uint8_t>(1, lastVelocity[musCh])});
            break;
        }
        case 2: {
            const unsigned bend = static_cast<unsigned>(r.u8()) << 6; // 8 -> 14 bit
            out.push_back({at, EventKind::Bend, ch, static_cast<std::uint8_t>(bend & 127),
                           static_cast<std::uint8_t>(bend >> 7)});
            break;
        }
        case 3: {
            const std::uint8_t ctrl = r.u8();
            if (ctrl == 10)
                out.push_back({at, EventKind::AllSoundOff, ch, 0, 0});
            else if (ctrl == 11)
                out.push_back({at, EventKind::AllNotesOff, ch, 0, 0});
            else if (ctrl == 14)
                out.push_back({at, EventKind::ResetControllers, ch, 0, 0});
            break;
        }
        case 4: {
            const std::uint8_t ctrl = r.u8();
            const std::uint8_t value = r.u8() & 127;
            if (ctrl == 0)
                out.push_back({at, EventKind::Program, ch, value, 0});
            else if (ctrl == 3)
                out.push_back({at, EventKind::Volume, ch, value, 0});
            else if (ctrl == 4)
                out.push_back({at, EventKind::Pan, ch, value, 0});
            break;
        }
        case 5:
            break;
        case 6:
            end = true;
            break;
        default:
            r.u8();
            break;
        }
        if (end)
            break;
        if (desc & 0x80)
            tick += r.varLen();
    }
    out.push_back({static_cast<std::uint32_t>(tick * samplesPerTick), EventKind::End, 0, 0, 0});
    return true;
}

// Standard MIDI File, format 0 or 1. Tracks are merged; tempo changes apply
// to all tracks.
bool convertMidi(const std::uint8_t* data, std::size_t length, float synthRate,
                 std::vector<Event>& out)
{
    if (length < 14 || std::memcmp(data, "MThd", 4) != 0)
        return false;
    ByteReader hdr(data + 8, 6);
    hdr.be(2); // format
    const unsigned trackCount = hdr.be(2);
    const unsigned division = hdr.be(2);
    if (division == 0 || (division & 0x8000))
        return false; // SMPTE timing is not used by Doom music

    struct Raw
    {
        std::uint32_t tick;
        std::uint32_t order;
        bool tempo;
        std::uint32_t tempoValue;
        Event e;
    };
    std::vector<Raw> raw;
    std::uint32_t order = 0;

    ByteReader file(data, length);
    file.skip(8 + 6);
    for (unsigned t = 0; t < trackCount && !file.done(); ++t) {
        if (std::memcmp(file.ptr(), "MTrk", 4) != 0)
            break;
        file.skip(4);
        const std::uint32_t trackLen = file.be(4);
        ByteReader tr(file.ptr(), std::min<std::size_t>(trackLen, length - (file.ptr() - data)));
        file.skip(trackLen);

        std::uint32_t tick = 0;
        std::uint8_t status = 0;
        while (!tr.done()) {
            tick += tr.varLen();
            std::uint8_t b = tr.u8();
            if (b == 0xff) { // meta event
                const std::uint8_t type = tr.u8();
                const std::uint32_t len = tr.varLen();
                if (type == 0x51 && len == 3) {
                    raw.push_back({tick, order++, true, tr.be(3), {}});
                } else {
                    tr.skip(len);
                    if (type == 0x2f)
                        break; // end of track
                }
                continue;
            }
            if (b == 0xf0 || b == 0xf7) { // sysex
                tr.skip(tr.varLen());
                continue;
            }
            std::uint8_t d1;
            if (b & 0x80) {
                status = b;
                d1 = tr.u8();
            } else {
                d1 = b; // running status
            }
            const std::uint8_t ch = status & 15;
            const auto push = [&](EventKind k, std::uint8_t a, std::uint8_t c) {
                raw.push_back({tick, order++, false, 0, {0, k, ch, a, c}});
            };
            switch (status & 0xf0) {
            case 0x80:
                tr.u8();
                push(EventKind::NoteOff, d1 & 127, 0);
                break;
            case 0x90:
                push(EventKind::NoteOn, d1 & 127, tr.u8() & 127);
                break;
            case 0xa0:
                tr.u8();
                break; // aftertouch
            case 0xb0: {
                const std::uint8_t v = tr.u8() & 127;
                if (d1 == 7)
                    push(EventKind::Volume, v, 0);
                else if (d1 == 10)
                    push(EventKind::Pan, v, 0);
                else if (d1 == 120)
                    push(EventKind::AllSoundOff, 0, 0);
                else if (d1 == 121)
                    push(EventKind::ResetControllers, 0, 0);
                else if (d1 == 123)
                    push(EventKind::AllNotesOff, 0, 0);
                break;
            }
            case 0xc0:
                push(EventKind::Program, d1 & 127, 0);
                break;
            case 0xd0:
                break; // channel pressure
            case 0xe0:
                push(EventKind::Bend, d1 & 127, tr.u8() & 127);
                break;
            default:
                break;
            }
        }
    }

    std::stable_sort(raw.begin(), raw.end(), [](const Raw& x, const Raw& y) {
        return x.tick != y.tick ? x.tick < y.tick : x.order < y.order;
    });

    // Walk in tick order converting to sample time through the tempo map.
    double samples = 0.0;
    double samplesPerTick = 500000.0 / 1e6 / division * synthRate; // 120 bpm default
    std::uint32_t lastTick = 0;
    for (const Raw& ev : raw) {
        samples += (ev.tick - lastTick) * samplesPerTick;
        lastTick = ev.tick;
        if (ev.tempo) {
            samplesPerTick = ev.tempoValue / 1e6 / division * synthRate;
            continue;
        }
        Event e = ev.e;
        e.sample = static_cast<std::uint32_t>(samples);
        out.push_back(e);
    }
    out.push_back({static_cast<std::uint32_t>(samples), EventKind::End, 0, 0, 0});
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Player
// ---------------------------------------------------------------------------

// Whole cache lines of its own (see MusicPlayer).
struct alignas(64) MusicPlayer::Impl
{
    int outputRate = 44100;
    float synthRate = 22050.0f; // synthesis runs at half rate, then upsampled

    std::array<Instrument, kInstrumentCount> instruments{};
    bool haveBank = false;

    // Score, pre-converted to timestamped events (MUS or MIDI source).
    std::vector<Event> events;
    std::size_t cursor = 0;
    std::uint32_t sampleClock = 0; // synth samples since the song (re)started
    bool playing = false;
    bool paused = false;
    bool looping = false;

    std::array<Channel, kChannels> channels{};
    std::array<Voice, kVoices> voices{};
    unsigned clock = 0;
    float gain = 0.0f;

    // LFOs
    float lfoPhaseAm = 0.0f;
    float lfoPhaseVib = 0.0f;

    // Upsampler state
    // Upsampler history: a ring of the last kHalfbandTaps synth samples per
    // side, stored twice so the window [histPos + 1, histPos + kHalfbandTaps]
    // is always contiguous.
    float histL[2 * kHalfbandTaps] = {};
    float histR[2 * kHalfbandTaps] = {};
    int histPos = 0;

    void resetUpsampler()
    {
        std::fill(std::begin(histL), std::end(histL), 0.0f);
        std::fill(std::begin(histR), std::end(histR), 0.0f);
        histPos = 0;
    }

    void configureRate(int rate)
    {
        outputRate = rate;
        synthRate = rate / 2.0f;
    }

    void resetChannels()
    {
        channels.fill(Channel{});
        for (auto& v : voices)
            v.active = false;
    }

    Voice& allocateVoice()
    {
        Voice* best = nullptr;
        for (auto& v : voices) {
            if (!v.active)
                return v;
        }
        // Steal: prefer the oldest released voice, then the oldest overall.
        for (auto& v : voices) {
            if (v.released && (!best || v.age < best->age))
                best = &v;
        }
        if (!best) {
            for (auto& v : voices) {
                if (!best || v.age < best->age)
                    best = &v;
            }
        }
        return *best;
    }

    float channelGain(const Channel& ch) const
    {
        const float v = ch.volume / 127.0f;
        return v * v; // closer to the OPL's logarithmic volume response
    }

    void updateFrequency(Voice& v)
    {
        const float bendSemitones = (channels[v.channel].bend - 8192) / 4096.0f; // +-2 semitones
        const float hz = noteToHz(v.noteWithOffset + bendSemitones);
        v.mod.setFrequency(hz, synthRate);
        v.car.setFrequency(hz, synthRate);
    }

    void noteOn(int ch, int note, int velocity)
    {
        int instrumentIndex;
        if (ch == kPercussionChannel) {
            if (note < kPercussionFirst || note > kPercussionLast)
                return;
            instrumentIndex = 128 + note - kPercussionFirst;
        } else {
            instrumentIndex = channels[ch].instrument & 127;
        }
        const Instrument& ins = instruments[instrumentIndex];
        const int voiceCount = (ins.flags & kFlagDoubleVoice) ? 2 : 1;

        for (int vi = 0; vi < voiceCount; ++vi) {
            const VoicePatch& patch = ins.voices[vi];
            Voice& v = allocateVoice();
            v = Voice{};
            v.active = true;
            v.channel = ch;
            v.key = note;
            v.age = ++clock;
            v.velocity = velocity / 127.0f;

            int base = (ins.flags & kFlagFixedPitch) ? ins.fixedNote : note;
            base += patch.baseNoteOffset;
            float detune = 0.0f;
            if (vi == 1) {
                // GENMIDI fine tuning: 128 = none, 1/64 semitone steps. The
                // integer halving is kept so the result is unchanged.
                const int steps32 = (ins.fineTuning / 2) - 64;
                detune = static_cast<float>(steps32) / 32.0f;
            }
            v.noteWithOffset = static_cast<float>(base) + detune;

            const int fb = (patch.feedback >> 1) & 7;
            v.additive = (patch.feedback & 1) != 0;
            v.feedbackScale = fb ? (1 << (fb - 1)) / 32.0f : 0.0f;

            v.mod.configure(patch.modulator, base, synthRate);
            v.car.configure(patch.carrier, base, synthRate);
            updateFrequency(v);
            v.mod.keyOn();
            v.car.keyOn();
        }
    }

    void noteOff(int ch, int note)
    {
        for (auto& v : voices) {
            if (v.active && !v.released && v.channel == ch && v.key == note) {
                v.released = true;
                v.mod.keyOff();
                v.car.keyOff();
            }
        }
    }

    void allNotesOff(int ch, bool immediate)
    {
        for (auto& v : voices) {
            if (!v.active || v.channel != ch)
                continue;
            if (immediate) {
                v.active = false;
                v.mod.amp = v.car.amp = 0.0f;
            } else {
                v.released = true;
                v.mod.keyOff();
                v.car.keyOff();
            }
        }
    }

    void dispatch(const Event& e)
    {
        Channel& chan = channels[e.channel];
        switch (e.kind) {
        case EventKind::NoteOn:
            if (e.b == 0)
                noteOff(e.channel, e.a);
            else
                noteOn(e.channel, e.a, e.b);
            break;
        case EventKind::NoteOff:
            noteOff(e.channel, e.a);
            break;
        case EventKind::Program:
            chan.instrument = e.a;
            break;
        case EventKind::Volume:
            chan.volume = e.a;
            break;
        case EventKind::Pan:
            chan.pan = e.a;
            break;
        case EventKind::Bend:
            chan.bend = e.a | (e.b << 7);
            for (auto& v : voices) {
                if (v.active && v.channel == e.channel)
                    updateFrequency(v);
            }
            break;
        case EventKind::AllSoundOff:
            allNotesOff(e.channel, true);
            break;
        case EventKind::AllNotesOff:
            allNotesOff(e.channel, false);
            break;
        case EventKind::ResetControllers:
            chan.volume = 100;
            chan.pan = 64;
            chan.bend = 8192;
            break;
        case EventKind::End:
            break;
        }
    }

    // Dispatches the events due at sampleClock; handles the end of the
    // score (loop or stop).
    void dispatchDue()
    {
        for (int pass = 0; pass < 2; ++pass) {
            while (playing && cursor < events.size() && events[cursor].sample <= sampleClock)
                dispatch(events[cursor++]);
            if (!playing || cursor < events.size())
                return;
            // (A score of no length, as Legacy of Rust's D_BLANK, plays
            // once: looped, it would never get past its start.)
            if (looping && !events.empty() && events.back().sample > 0) {
                cursor = 0;
                sampleClock = 0;
                continue; // the events at the start are due now
            }
            playing = false;
            for (auto& v : voices) {
                v.released = true;
                v.mod.keyOff();
                v.car.keyOff();
            }
            return;
        }
    }

    // The music off (its volume at 0): `count` synth samples' worth of the
    // score played without synthesis, so the song keeps its place (turned
    // up again, it goes on where it would have been). Its notes are cut:
    // nothing left over to sound when it comes back.
    void advanceSilently(int count)
    {
        int done = 0;
        while (done < count && playing) {
            dispatchDue();
            int n = count - done;
            if (playing && cursor < events.size())
                n = static_cast<int>(
                    std::min<std::uint32_t>(n, events[cursor].sample - sampleClock));
            sampleClock += n;
            done += n;
        }
        for (auto& v : voices) {
            v.active = false;
            v.mod.amp = v.car.amp = 0.0f;
        }
    }

    // Renders `count` synth samples, in blocks that end at score events so
    // every event lands on its exact sample.
    void generate(float* outL, float* outR, int count)
    {
        int done = 0;
        std::uint32_t loops = 0;
        while (done < count) {
            platform::traceAudio(platform::kTraceLoops, ++loops);
            platform::traceAudio(platform::kTraceCursor, static_cast<std::uint32_t>(cursor));
            platform::traceAudio(platform::kTraceClock, sampleClock);
            platform::traceAudio(platform::kTraceEvents, static_cast<std::uint32_t>(events.size()));
            platform::traceAudio(platform::kTraceStep, platform::kStepDispatch);
            dispatchDue();
            int n = std::min(count - done, kControlSamples);
            if (playing && cursor < events.size())
                n = static_cast<int>(
                    std::min<std::uint32_t>(n, events[cursor].sample - sampleClock));
            platform::traceAudio(platform::kTraceStep, platform::kStepSynth);
            synthesizeBlock(outL + done, outR + done, n);
            sampleClock += n;
            done += n;
        }
    }

    void synthesizeBlock(float* outL, float* outR, int n)
    {
        // OPL LFOs: tremolo 1 dB at 3.7 Hz, vibrato ~7 cents at 6.1 Hz.
        const auto samples = static_cast<float>(n);
        lfoPhaseAm += 3.7f * samples / synthRate;
        lfoPhaseVib += 6.1f * samples / synthRate;
        if (lfoPhaseAm >= 1.0f)
            lfoPhaseAm -= 1.0f;
        if (lfoPhaseVib >= 1.0f)
            lfoPhaseVib -= 1.0f;
        const float tremoloDb = 0.5f * (1.0f + sineCycles(lfoPhaseAm));
        const float vibratoMul = 1.0f + 0.004f * sineCycles(lfoPhaseVib);
        const Tables& t = tables();

        std::fill(outL, outL + n, 0.0f);
        std::fill(outR, outR + n, 0.0f);
        // Phase modulation in table steps.
        constexpr float kModulationSteps = kModulationDepth * kSineSize;
        for (auto& v : voices) {
            if (!v.active)
                continue;
            v.mod.beginBlock(n, vibratoMul, tremoloDb, t);
            v.car.beginBlock(n, vibratoMul, tremoloDb, t);

            const Channel& ch = channels[v.channel];
            const float g = v.velocity * channelGain(ch) * gain;
            // Constant-power pan; MUS pan 0 = left, 127 = right.
            const float pan = static_cast<float>(ch.pan) / 127.0f;
            const float gl = g * std::sqrt(1.0f - pan);
            const float gr = g * std::sqrt(pan);
            const float fbSteps = 0.5f * v.feedbackScale * kSineSize;

            float fb0 = v.fb[0];
            float fb1 = v.fb[1];
            if (v.additive) {
                for (int i = 0; i < n; ++i) {
                    const float m = v.mod.sample(static_cast<int>((fb0 + fb1) * fbSteps));
                    fb1 = fb0;
                    fb0 = m;
                    const float s = m + v.car.sample(0);
                    outL[i] += s * gl;
                    outR[i] += s * gr;
                }
            } else {
                for (int i = 0; i < n; ++i) {
                    const float m = v.mod.sample(static_cast<int>((fb0 + fb1) * fbSteps));
                    fb1 = fb0;
                    fb0 = m;
                    const float s = v.car.sample(static_cast<int>(m * kModulationSteps));
                    outL[i] += s * gl;
                    outR[i] += s * gr;
                }
            }
            v.fb[0] = fb0;
            v.fb[1] = fb1;

            if (v.finished()) {
                v.active = false;
                v.mod.amp = v.car.amp = 0.0f;
            }
        }
    }
};

MusicPlayer::MusicPlayer() : impl_(std::make_unique<Impl>())
{
    // Build the lookup tables now: render() may run on another CPU (the
    // PSP's Media Engine), which must not run their one-time initialisation.
    tables();
    halfband();
    impl_->configureRate(44100);
    setVolume(8);
}

MusicPlayer::~MusicPlayer() = default;

void MusicPlayer::setOutputRate(int rate)
{
    impl_->configureRate(rate);
}

void MusicPlayer::setInstrumentBank(const std::uint8_t* genmidi, std::size_t length)
{
    if (!genmidi || length < kGenmidiHeader + kInstrumentSize * kInstrumentCount ||
        std::memcmp(genmidi, "#OPL_II#", 8) != 0) {
        impl_->haveBank = false;
        return;
    }
    for (int i = 0; i < kInstrumentCount; ++i)
        impl_->instruments[i] = parseInstrument(genmidi + kGenmidiHeader + i * kInstrumentSize);
    impl_->haveBank = true;
    (void)tables(); // build lookup tables on the game thread
}

struct MusicPlayer::Score
{
    std::vector<Event> events;
};

void MusicPlayer::ScoreDeleter::operator()(Score* score) const
{
    delete score;
}

MusicPlayer::ScorePtr MusicPlayer::convert(const std::uint8_t* data, std::size_t length) const
{
    if (!data)
        return nullptr;
    ScorePtr score(new Score);
    if (!convertMus(data, length, impl_->synthRate, score->events) &&
        !convertMidi(data, length, impl_->synthRate, score->events))
        return nullptr;
    return score;
}

bool MusicPlayer::install(ScorePtr score)
{
    unload();
    if (!score)
        return false;
    impl_->events.swap(score->events); // the old events are freed with `score`
    return true;
}

bool MusicPlayer::load(const std::uint8_t* data, std::size_t length)
{
    return install(convert(data, length));
}

void MusicPlayer::unload()
{
    stop();
    std::vector<Event>().swap(impl_->events); // (its memory too: up to half a MB)
}

void MusicPlayer::play(bool looping)
{
    if (impl_->events.empty() || !impl_->haveBank)
        return;
    impl_->resetChannels();
    impl_->cursor = 0;
    impl_->sampleClock = 0;
    impl_->looping = looping;
    impl_->playing = true;
    impl_->paused = false;
}

void MusicPlayer::stop()
{
    impl_->playing = false;
    for (auto& v : impl_->voices) {
        v.active = false;
        v.mod.amp = v.car.amp = 0.0f;
    }
}

void MusicPlayer::pause(bool paused)
{
    impl_->paused = paused;
}

void MusicPlayer::setVolume(int volume)
{
    // Headroom for ~8 simultaneous full-scale voices plus sound effects.
    impl_->gain = std::clamp(volume, 0, 15) / 15.0f * 9000.0f;
}

void MusicPlayer::render(std::int16_t* out, std::size_t frames)
{
    platform::traceAudio(platform::kTraceStep, platform::kStepMusicStart);
    Impl& m = *impl_;
    if (m.paused || (!m.playing && std::none_of(m.voices.begin(), m.voices.end(),
                                                [](const Voice& v) { return v.active; }))) {
        std::fill(out, out + frames * 2, std::int16_t{0});
        m.resetUpsampler();
        return;
    }
    // Music off: nothing made, the song kept in step (the Media Engine's
    // time and memory traffic left to the game).
    if (m.gain == 0.0f) {
        std::fill(out, out + frames * 2, std::int16_t{0});
        m.advanceSilently(static_cast<int>((frames + 1) / 2));
        m.resetUpsampler();
        return;
    }

    auto clamp16 = [](float v) {
        return static_cast<std::int16_t>(std::clamp(v, -32768.0f, 32767.0f));
    };

    // Each synthesized sample yields two output frames (halfband upsampling,
    // a delay of kHalfbandTaps / 2 synth samples).
    constexpr int kChunk = 256;
    float l[kChunk];
    float r[kChunk];
    const float* c = halfband().coef;
    constexpr int kCentre = kHalfbandTaps / 2 - 1; // the sample before the midpoint
    std::size_t frame = 0;
    while (frame < frames) {
        const auto pairs =
            static_cast<int>(std::min<std::size_t>(kChunk, (frames - frame + 1) / 2));
        m.generate(l, r, pairs);
        platform::traceAudio(platform::kTraceStep, platform::kStepUpsample);
        for (int k = 0; k < pairs; ++k, frame += 2) {
            // Append the new sample; the window is oldest..newest.
            const int pos = m.histPos;
            m.histL[pos] = m.histL[pos + kHalfbandTaps] = l[k];
            m.histR[pos] = m.histR[pos + kHalfbandTaps] = r[k];
            m.histPos = (pos + 1) % kHalfbandTaps;
            const float* wl = m.histL + pos + 1;
            const float* wr = m.histR + pos + 1;
            float midL = 0.0f;
            float midR = 0.0f;
            for (int t = 0; t < kHalfbandTaps; ++t) {
                midL += c[t] * wl[t];
                midR += c[t] * wr[t];
            }
            out[frame * 2 + 0] = clamp16(wl[kCentre]);
            out[frame * 2 + 1] = clamp16(wr[kCentre]);
            if (frame + 1 < frames) {
                out[frame * 2 + 2] = clamp16(midL);
                out[frame * 2 + 3] = clamp16(midR);
            }
        }
    }
    platform::traceAudio(platform::kTraceStep, platform::kStepMusicDone);
}

} // namespace engine::audio
