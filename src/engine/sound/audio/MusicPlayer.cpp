// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/MusicPlayer.h"

#include "sound/audio/OplDriver.h"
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
    Synth synth = Synth::Opl2;
    OplDriver opl;
    std::unique_ptr<SoundFontSynth> font;
    bool onFont = false; // the SoundFont plays (chosen, and there is one)
    bool haveBank = false;

    // Score, pre-converted to timestamped events (MUS or MIDI source).
    std::vector<Event> events;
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
        if (onFont) {
            SoundFontSynth& f = *font;
            switch (e.kind) {
            case EventKind::NoteOn:
                f.noteOn(e.channel, e.a, e.b);
                break;
            case EventKind::NoteOff:
                f.noteOff(e.channel, e.a);
                break;
            case EventKind::Program:
                f.programChange(e.channel, e.a);
                break;
            case EventKind::Volume:
                f.channelVolume(e.channel, e.a);
                break;
            case EventKind::Pan:
                f.channelPan(e.channel, e.a);
                break;
            case EventKind::Bend:
                f.pitchBend(e.channel, e.a | (e.b << 7));
                break;
            case EventKind::AllNotesOff:
                f.allNotesOff(e.channel);
                break;
            case EventKind::AllSoundOff:
                f.allSoundOff(e.channel);
                break;
            case EventKind::ResetControllers:
                f.resetControllers(e.channel);
                break;
            case EventKind::End:
                break;
            }
            return;
        }
        switch (e.kind) {
        case EventKind::NoteOn:
            opl.noteOn(e.channel, e.a, e.b);
            break;
        case EventKind::NoteOff:
            opl.noteOff(e.channel, e.a);
            break;
        case EventKind::Program:
            opl.programChange(e.channel, e.a);
            break;
        case EventKind::Volume:
            opl.channelVolume(e.channel, e.a);
            break;
        case EventKind::Pan:
            opl.channelPan(e.channel, e.a);
            break;
        case EventKind::Bend:
            opl.pitchBend(e.channel, e.b); // the MSB only, as Doom
            break;
        case EventKind::AllNotesOff:
            opl.allNotesOff(e.channel);
            break;
        case EventKind::AllSoundOff:      // (DMX knows neither:
        case EventKind::ResetControllers: //  Doom ignores them)
        case EventKind::End:
            break;
        }
    }

    // The synthesizer playing now: the OPL chip or the SoundFont.
    void startSong()
    {
        if (onFont)
            font->startSong();
        else
            opl.startSong();
    }
    void releaseAll()
    {
        if (onFont)
            font->releaseAll();
        else
            opl.releaseAll();
    }
    void applyVolume()
    {
        opl.setMusicVolume(volume * 8);
        if (font)
            font->setMusicVolume(volume);
    }
    // Chooses what plays from `synth` and the SoundFont there is; what
    // sounded is cut (the OPL chip reset), the song goes on.
    void applySynth()
    {
        const bool wasPlaying = playing;
        releaseAll();
        onFont = synth == Synth::SoundFont && font != nullptr;
        if (!onFont)
            opl.reset(synth == Synth::Opl3, outputRate);
        applyVolume();
        startSong();
        sounding = wasPlaying;
        playing = wasPlaying;
        // (The song's instruments and volumes are set by its first events;
        // those since its start are not played again: it goes on as it is.)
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
                startSong(); // as Doom restarts a song: its channels anew
                continue;    // the events at the start are due now
            }
            playing = false;
            releaseAll();
            return;
        }
    }

    // Samples until the next event (or `limit`).
    int untilNextEvent(int limit) const
    {
        if (playing && cursor < events.size())
            return static_cast<int>(std::min<std::uint32_t>(static_cast<std::uint32_t>(limit),
                                                            events[cursor].sample - sampleClock));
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
        releaseAll();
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
            platform::traceAudio(platform::kTraceEvents, static_cast<std::uint32_t>(events.size()));
            int n = count - done;
            if (!paused) {
                platform::traceAudio(platform::kTraceStep, platform::kStepDispatch);
                dispatchDue();
                n = std::max(1, untilNextEvent(n));
            }
            platform::traceAudio(platform::kTraceStep, platform::kStepSynth);
            const auto at = static_cast<std::size_t>(done) * 2;
            if (onFont)
                font->render(out + at, static_cast<std::size_t>(n));
            else
                opl.render(out + at, static_cast<std::size_t>(n));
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
    impl_->releaseAll();
    impl_->onFont = false;
    std::swap(impl_->font, font);
    impl_->applySynth();
    return font;
}

void MusicPlayer::setInstrumentBank(const std::uint8_t* genmidi, std::size_t length)
{
    impl_->haveBank = impl_->opl.setBank(genmidi, length);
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
    const auto rate = static_cast<float>(impl_->outputRate);
    if (!convertMus(data, length, rate, score->events) &&
        !convertMidi(data, length, rate, score->events))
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
    impl_->releaseAll();
    impl_->startSong();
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
    impl_->releaseAll();
}

void MusicPlayer::pause(bool paused)
{
    if (paused && !impl_->paused) {
        if (impl_->onFont)
            impl_->font->pauseNotes();
        else
            impl_->opl.pauseNotes();
    }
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
    m.generate(out, static_cast<int>(frames));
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
