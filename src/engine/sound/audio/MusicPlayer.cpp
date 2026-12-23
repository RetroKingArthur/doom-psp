// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/MusicPlayer.h"

#include "sound/audio/OplSynth.h"
#include "sound/audio/SoundFontSynth.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace engine::audio {

namespace {

// ---------------------------------------------------------------------------
// Score conversion: MUS and Standard MIDI File -> timestamped events
// ---------------------------------------------------------------------------

enum class EventKind : std::uint8_t
{
    NoteOn,
    NoteOff,
    Program,
    Controller, // a: its number (MIDI's), b: its value
    Bend,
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
            // System events, as MIDI's controllers (as mus2mid gives them):
            // all sounds off, all notes off, mono, poly, reset controllers.
            static constexpr std::uint8_t kSystem[15] = {0, 0, 0,   0,   0,   0,   0,  0,
                                                         0, 0, 120, 123, 126, 127, 121};
            const std::uint8_t ctrl = r.u8();
            if (ctrl >= 10 && ctrl <= 14)
                out.push_back({at, EventKind::Controller, ch, kSystem[ctrl], 0});
            break;
        }
        case 4: {
            // 0 the program; then bank, modulation, volume, pan, expression,
            // reverb, chorus, sustain, soft pedal, as MIDI's numbers.
            static constexpr std::uint8_t kControllers[10] = {0, 0, 1, 7, 10, 11, 91, 93, 64, 67};
            const std::uint8_t ctrl = r.u8();
            const std::uint8_t value = r.u8() & 127;
            if (ctrl == 0)
                out.push_back({at, EventKind::Program, ch, value, 0});
            else if (ctrl < 10)
                out.push_back({at, EventKind::Controller, ch, kControllers[ctrl], value});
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

// A Standard MIDI File's events, track after track as they are read: f(tick,
// event) for each one played, and for each tempo change (the event's channel
// kTempoChannel, its sample the tempo). Returns false if it is not one.
constexpr std::uint8_t kTempoChannel = 0xff;

template <typename F>
bool readMidiTracks(const std::uint8_t* data, std::size_t length, F&& f)
{
    if (length < 14 || std::memcmp(data, "MThd", 4) != 0)
        return false;
    ByteReader hdr(data + 8, 6);
    hdr.be(2); // format
    const unsigned trackCount = hdr.be(2);
    const unsigned division = hdr.be(2);
    if (division == 0 || (division & 0x8000))
        return false; // SMPTE timing is not used by Doom music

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
                    f(tick, Event{tr.be(3), EventKind::End, kTempoChannel, 0, 0});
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
                f(tick, Event{0, k, ch, a, c});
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
            case 0xb0: // every controller: what each synthesizer takes of them is its own
                push(EventKind::Controller, d1 & 127, tr.u8() & 127);
                break;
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
    return true;
}

// Standard MIDI File, format 0 or 1. Tracks are merged; tempo changes apply
// to all tracks. (Read twice, counted first: each array taken once at its
// size, sorted where it is. A big song's growing arrays and the sort's
// buffer wanted a megabyte in one piece, more than a 32 MB PSP had left
// starting a level from the title screen.)
bool convertMidi(const std::uint8_t* data, std::size_t length, float synthRate,
                 std::vector<Event>& out)
{
    std::size_t count = 0;
    std::size_t played = 0;
    if (!readMidiTracks(data, length, [&](std::uint32_t, const Event& e) {
            ++count;
            played += e.channel != kTempoChannel;
        }))
        return false;
    const unsigned division = ByteReader(data + 12, 2).be(2);

    // Each event, where it was read (the order of those at one tick).
    struct Raw
    {
        std::uint32_t tick;
        std::uint32_t order;
        Event e;
    };
    std::vector<Raw> raw;
    raw.reserve(count);
    readMidiTracks(data, length, [&raw](std::uint32_t tick, const Event& e) {
        raw.push_back({tick, static_cast<std::uint32_t>(raw.size()), e});
    });
    std::sort(raw.begin(), raw.end(), [](const Raw& x, const Raw& y) {
        return x.tick != y.tick ? x.tick < y.tick : x.order < y.order;
    });

    // Walk in tick order converting to sample time through the tempo map.
    out.reserve(out.size() + played + 1);
    double samples = 0.0;
    double samplesPerTick = 500000.0 / 1e6 / division * synthRate; // 120 bpm default
    std::uint32_t lastTick = 0;
    for (const Raw& ev : raw) {
        samples += (ev.tick - lastTick) * samplesPerTick;
        lastTick = ev.tick;
        if (ev.e.channel == kTempoChannel) {
            samplesPerTick = ev.e.sample / 1e6 / division * synthRate;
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
    Synth synth = Synth::Opl2; // chosen
    OplSynth opl;
    std::unique_ptr<SoundFontSynth> font;
    MusicSynth* active = &opl; // what plays (the OPL chip when there is no SoundFont)
    bool haveBank = false;

    // Score, pre-converted to timestamped events (MUS or MIDI source): the
    // object as the game made it, held and read, never written (the game
    // frees it when it comes back: no line of it in the renderer's cache to
    // be written over it).
    ScorePtr score;
    const std::vector<Event> none{};
    const std::vector<Event>* events = &none;
    std::size_t cursor = 0;
    std::uint32_t sampleClock = 0; // output samples since the song (re)started
    bool playing = false;
    bool paused = false;
    bool looping = false;
    bool sounding = false;      // the chip may still ring (a song played since its reset)
    std::uint32_t quietFor = 0; // samples rendered since the song ended
    int volume = 8;             // 0..15

    void dispatch(const Event& e)
    {
        MusicSynth& m = *active;
        switch (e.kind) {
        case EventKind::NoteOn:
            m.noteOn(e.channel, e.a, e.b);
            break;
        case EventKind::NoteOff:
            m.noteOff(e.channel, e.a);
            break;
        case EventKind::Program:
            m.programChange(e.channel, e.a);
            break;
        case EventKind::Controller:
            m.controller(e.channel, e.a, e.b);
            break;
        case EventKind::Bend:
            m.pitchBend(e.channel, e.a | (e.b << 7));
            break;
        case EventKind::End:
            break;
        }
    }

    void applyVolume()
    {
        opl.setMusicVolume(volume);
        if (font)
            font->setMusicVolume(volume);
    }
    // Chooses what plays from `synth` and the SoundFont there is; what
    // sounded is cut (the OPL chip reset), the song goes on.
    void applySynth()
    {
        const bool wasPlaying = playing;
        active->releaseAll();
        if (synth == Synth::SoundFont && font) {
            active = font.get();
        } else {
            opl.reset(synth == Synth::Opl3, outputRate);
            active = &opl;
        }
        applyVolume();
        active->startSong();
        sounding = wasPlaying;
        playing = wasPlaying;
        if (wasPlaying)
            catchUp();
    }

    // The song so far, given to the synthesizer just chosen: its programs,
    // controllers and bends up to the cursor, in order, then the notes still
    // held there (by their key, or by the sustain pedal) started again. So a
    // song switched in its middle goes on as it was, not on the defaults.
    void catchUp()
    {
        // Each channel as the score has left it: the last of each controller,
        // program and bend, not every one on the way (a song minutes in has
        // thousands: replayed, one block took 1.8 s on the PSP). MUS has no
        // sequences of controllers (no RPNs), so the last value is the value.
        constexpr int kSustain = 64;
        constexpr int kBank = 0;
        constexpr int kResetAll = 121;
        struct Channel
        {
            std::int8_t controller[128]; // (-1: none; values are 0 to 127)
            std::int8_t program = -1;
            std::int8_t bankAtProgram = -1; // (MIDI takes the bank at a program change)
            bool reset = false;
            bool bent = false;
            Event bend{};
        };
        Channel channels[16];
        for (Channel& c : channels)
            std::fill(std::begin(c.controller), std::end(c.controller), std::int8_t{-1});
        std::uint8_t held[16][128] = {}; // velocity; bit 7: held by the pedal only
        bool pedal[16] = {};
        for (std::size_t i = 0; i < cursor && i < events->size(); ++i) {
            const Event& e = (*events)[i];
            const int ch = e.channel & 15;
            Channel& c = channels[ch];
            switch (e.kind) {
            case EventKind::NoteOn:
                held[ch][e.a & 127] = static_cast<std::uint8_t>(e.b & 127);
                break;
            case EventKind::NoteOff:
                held[ch][e.a & 127] = pedal[ch] && held[ch][e.a & 127]
                                          ? static_cast<std::uint8_t>(held[ch][e.a & 127] | 128)
                                          : 0;
                break;
            case EventKind::Controller:
                if (e.a == 120 || e.a == 123) {
                    std::fill(std::begin(held[ch]), std::end(held[ch]), std::uint8_t{0});
                    break; // (nothing sounds yet: no need to send it)
                }
                if (e.a == kSustain) {
                    pedal[ch] = e.b >= 64;
                    if (!pedal[ch])
                        for (std::uint8_t& h : held[ch])
                            h = (h & 128) ? 0 : h;
                }
                if (e.a == kResetAll) { // (what came before it is gone)
                    std::fill(std::begin(c.controller), std::end(c.controller), std::int8_t{-1});
                    c.reset = true;
                    c.bent = false;
                    pedal[ch] = false;
                    break;
                }
                c.controller[e.a & 127] = static_cast<std::int8_t>(e.b & 127);
                break;
            case EventKind::Program:
                c.program = static_cast<std::int8_t>(e.a & 127);
                c.bankAtProgram = c.controller[kBank];
                break;
            case EventKind::Bend:
                c.bend = e;
                c.bent = true;
                break;
            case EventKind::End:
                break;
            }
        }
        for (int ch = 0; ch < 16; ++ch) {
            const Channel& c = channels[ch];
            const auto send = [&](EventKind kind, int a, int b) {
                Event e{};
                e.kind = kind;
                e.channel = static_cast<std::uint8_t>(ch);
                e.a = static_cast<std::uint8_t>(a);
                e.b = static_cast<std::uint8_t>(b);
                dispatch(e);
            };
            if (c.reset)
                send(EventKind::Controller, kResetAll, 0);
            if (c.program >= 0) {
                if (c.bankAtProgram >= 0)
                    send(EventKind::Controller, kBank, c.bankAtProgram);
                send(EventKind::Program, c.program, 0);
            }
            for (int n = 0; n < 128; ++n)
                if (c.controller[n] >= 0 && !(n == kBank && c.controller[n] == c.bankAtProgram))
                    send(EventKind::Controller, n, c.controller[n]);
            if (c.bent)
                dispatch(c.bend);
        }
        for (int ch = 0; ch < 16; ++ch)
            for (int key = 0; key < 128; ++key)
                if (const int velocity = held[ch][key] & 127)
                    active->noteOn(ch, key, velocity);
    }

    // Dispatches the events due at sampleClock; handles the end of the
    // score (loop or stop).
    void dispatchDue()
    {
        for (int pass = 0; pass < 2; ++pass) {
            while (playing && cursor < events->size() && (*events)[cursor].sample <= sampleClock)
                dispatch((*events)[cursor++]);
            if (!playing || cursor < events->size())
                return;
            // (A score of no length, as Legacy of Rust's D_BLANK, plays
            // once: looped, it would never get past its start.)
            if (looping && !events->empty() && events->back().sample > 0) {
                cursor = 0;
                sampleClock = 0;
                active->startSong(); // as Doom restarts a song: its channels anew
                continue;            // the events at the start are due now
            }
            playing = false;
            active->releaseAll();
            return;
        }
    }

    // Samples until the next event (or `limit`).
    int untilNextEvent(int limit) const
    {
        if (playing && cursor < events->size())
            return static_cast<int>(std::min<std::uint32_t>(
                static_cast<std::uint32_t>(limit), (*events)[cursor].sample - sampleClock));
        return limit;
    }

    // The music off (its volume at 0): `count` samples' worth of the score
    // played without the chip running, so the song keeps its place (turned
    // up again, it goes on where it would have been). Its notes are let
    // go: nothing left over to sound when it comes back.
    void advanceSilently(int count)
    {
        int done = 0;
        while (done < count && playing) {
            dispatchDue();
            const int n = untilNextEvent(count - done);
            sampleClock += static_cast<std::uint32_t>(n);
            done += n;
        }
        active->releaseAll();
    }

    // Renders `count` frames, in pieces that end at score events so every
    // event lands on its exact sample. Paused, the score waits and the
    // chip rings on (the notes let go at the pause).
    void generate(std::int16_t* out, int count)
    {
        int done = 0;
        std::uint32_t loops = 0;
        while (done < count) {
            platform::traceAudio(platform::kTraceLoops, ++loops);
            platform::traceAudio(platform::kTraceCursor, static_cast<std::uint32_t>(cursor));
            platform::traceAudio(platform::kTraceClock, sampleClock);
            platform::traceAudio(platform::kTraceEvents,
                                 static_cast<std::uint32_t>(events->size()));
            int n = count - done;
            if (!paused) {
                platform::traceAudio(platform::kTraceStep, platform::kStepDispatch);
                dispatchDue();
                n = std::max(1, untilNextEvent(n));
            }
            platform::traceAudio(platform::kTraceStep, platform::kStepSynth);
            active->render(out + static_cast<std::size_t>(done) * 2, static_cast<std::size_t>(n));
            if (!paused)
                sampleClock += static_cast<std::uint32_t>(n);
            done += n;
        }
    }
};

MusicPlayer::MusicPlayer() : impl_(std::make_unique<Impl>())
{
    impl_->opl.reset(false, impl_->outputRate);
    setVolume(8);
}

MusicPlayer::~MusicPlayer() = default;

void MusicPlayer::setOutputRate(int rate)
{
    impl_->outputRate = rate;
    impl_->opl.reset(impl_->synth == Synth::Opl3, rate);
    impl_->sounding = false;
}

void MusicPlayer::setSynth(Synth synth)
{
    if (impl_->synth == synth)
        return;
    impl_->synth = synth;
    impl_->applySynth();
}

MusicPlayer::Synth MusicPlayer::synth() const
{
    return impl_->synth;
}

std::unique_ptr<SoundFontSynth> MusicPlayer::setSoundFont(std::unique_ptr<SoundFontSynth> font)
{
    // What sounds let go on the one playing, before it may go.
    impl_->active->releaseAll();
    impl_->active = &impl_->opl;
    std::swap(impl_->font, font);
    impl_->applySynth();
    return font;
}

void MusicPlayer::setInstrumentBank(const std::uint8_t* genmidi, std::size_t length)
{
    impl_->haveBank = impl_->opl.setBank(genmidi, length);
    // (A song on the OPL: from where it is, its own programs on the new
    // instruments, not the first one on every channel.)
    if (impl_->playing && impl_->active == &impl_->opl)
        impl_->applySynth();
}

struct MusicPlayer::Score
{
    std::vector<Event> events;
};

std::size_t MusicPlayer::events(const Score& score)
{
    return score.events.size();
}

void MusicPlayer::ScoreDeleter::operator()(Score* score) const
{
    delete score;
}

MusicPlayer::ScorePtr MusicPlayer::convert(const std::uint8_t* data, std::size_t length) const
{
    if (!data)
        return nullptr;
    ScorePtr score(new Score);
    const auto rate = static_cast<float>(impl_->outputRate);
    if (!convertMus(data, length, rate, score->events) &&
        !convertMidi(data, length, rate, score->events))
        return nullptr;
    return score;
}

bool MusicPlayer::install(ScorePtr score)
{
    const bool any = score != nullptr;
    swapScore(std::move(score)); // (the old events freed with what it gives back)
    return any;
}

MusicPlayer::ScorePtr MusicPlayer::swapScore(ScorePtr score)
{
    stop();
    ScorePtr old = std::move(impl_->score);
    impl_->score = std::move(score);
    impl_->events = impl_->score ? &impl_->score->events : &impl_->none;
    return old; // (null if there was none)
}

bool MusicPlayer::playing() const
{
    return impl_->playing;
}

bool MusicPlayer::load(const std::uint8_t* data, std::size_t length)
{
    return install(convert(data, length));
}

void MusicPlayer::unload()
{
    swapScore(nullptr); // (its memory too: up to half a MB)
}

void MusicPlayer::play(bool looping)
{
    if (impl_->events->empty() || !impl_->haveBank)
        return;
    impl_->active->releaseAll();
    impl_->active->startSong();
    impl_->cursor = 0;
    impl_->sampleClock = 0;
    impl_->looping = looping;
    impl_->playing = true;
    impl_->paused = false;
    impl_->sounding = true;
    impl_->quietFor = 0;
}

void MusicPlayer::stop()
{
    impl_->playing = false;
    impl_->active->releaseAll();
}

void MusicPlayer::pause(bool paused)
{
    if (paused && !impl_->paused)
        impl_->active->pauseNotes();
    impl_->paused = paused;
}

void MusicPlayer::setVolume(int volume)
{
    impl_->volume = std::clamp(volume, 0, 15);
    impl_->applyVolume();
}

void MusicPlayer::render(std::int16_t* out, std::size_t frames)
{
    platform::traceAudio(platform::kTraceStep, platform::kStepMusicStart);
    platform::traceAudio(platform::kTraceSynth, 0); // (silent, unless played below)
    platform::traceAudio(platform::kTraceVoices, 0);
    Impl& m = *impl_;
    // Nothing played since the chip was reset: silence, the chip left
    // alone (the Media Engine's time and memory traffic left to the game).
    if (!m.sounding) {
        std::fill(out, out + frames * 2, std::int16_t{0});
        return;
    }
    // Music off: nothing made, the song kept in step.
    if (m.volume == 0) {
        std::fill(out, out + frames * 2, std::int16_t{0});
        if (!m.paused)
            m.advanceSilently(static_cast<int>(frames));
        return;
    }
    // What plays it, for the log, before it does (a block caught late in
    // the middle of it says so too).
    const Synth playing = m.active == &m.opl ? (m.synth == Synth::Opl3 ? Synth::Opl3 : Synth::Opl2)
                                             : Synth::SoundFont;
    platform::traceAudio(platform::kTraceSynth, 1 + static_cast<std::uint32_t>(playing));
    m.generate(out, static_cast<int>(frames));
    platform::traceAudio(platform::kTraceVoices,
                         static_cast<std::uint32_t>(m.active->activeVoices()));
    // Two seconds after a song has ended its last notes have died away:
    // the chip is left alone from then on.
    if (!m.playing) {
        m.quietFor += static_cast<std::uint32_t>(frames);
        if (m.quietFor > static_cast<std::uint32_t>(m.outputRate) * 2)
            m.sounding = false;
    }
    platform::traceAudio(platform::kTraceStep, platform::kStepMusicDone);
}

} // namespace engine::audio
