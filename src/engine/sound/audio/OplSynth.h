// SPDX-License-Identifier: GPL-2.0-or-later
//
// Doom's music as DOS played it: the DMX library driving an OPL chip, with
// the instruments of the IWAD's GENMIDI lump, on an emulated chip (Nuked
// OPL3). The driver's rules (which voice a note takes, which is given up
// when all are busy, how note and channel volume combine, the frequency
// table, the stereo of OPL3 mode) follow Doom 1.9's, as Chocolate Doom
// reproduces them in i_oplmusic.c (Copyright 2005-2014 Simon Howard), from
// which this is ported.
//
// OPL2 is what Doom used on a Sound Blaster: 9 voices, mono. OPL3 is DMX's
// own extension (its "-opl3" option): 18 voices, double-voice instruments in
// full, and left or right by channel.
//
// Everything is plain arithmetic and fixed memory: render() runs on the
// PSP's Media Engine, which must not call the C library.
//
#pragma once

#include "sound/audio/MusicSynth.h"

#include "sound/audio/OplChip.h"

#include <memory>

#include <cstddef>
#include <cstdint>

namespace engine::audio {

class OplSynth final : public MusicSynth
{
public:
    static constexpr int kChannels = 16;

    // Which emulator plays: DOSBox's DBOPL (fast) or Nuked OPL3 (exact, the
    // default). Takes effect at the next reset().
    void useFastChip(bool fast) { chip_ = fast ? fast_.get() : exact_.get(); }
    bool fastChip() const { return chip_ == fast_.get(); }

    // The chip reset, its registers set as Doom does at start-up, every voice
    // free. OPL3: 18 voices and stereo; else OPL2's 9.
    void reset(bool opl3, int sampleRate);

    // GENMIDI lump contents (copied). False if it is not one.
    bool setBank(const std::uint8_t* genmidi, std::size_t length);

    // MusicSynth. (The volume: Doom's 0..15, times 8 as its driver took it.
    // Of the pitch bend Doom reads only the high 7 bits. Paused, only the
    // melodic voices' keys are let go, as Doom does.)
    const char* name() const override { return opl3_ ? "OPL3" : "OPL2"; }
    void startSong() override;
    void releaseAll() override;
    void pauseNotes() override;
    void setMusicVolume(int volume) override;
    void noteOn(int channel, int key, int velocity) override;
    void noteOff(int channel, int key) override;
    void programChange(int channel, int program) override;
    void pitchBend(int channel, int value14) override;
    void controller(int channel, int number, int value) override;
    int activeVoices() const override { return allocatedCount_; }
    void render(std::int16_t* out, std::size_t frames) override;

private:
    struct Operator
    {
        std::uint8_t tremolo, attack, sustain, waveform, scale, level;
    };
    struct VoiceData
    {
        Operator modulator;
        std::uint8_t feedback;
        Operator carrier;
        std::int16_t baseNoteOffset;
    };
    struct Instrument
    {
        std::uint16_t flags;
        std::uint8_t fineTuning;
        std::uint8_t fixedNote;
        VoiceData voices[2];
    };
    struct Channel
    {
        const Instrument* instrument = nullptr;
        int volume = 0;
        int volumeBase = 0;
        int pan = 0x30;
        int bend = 0;
    };
    struct Voice
    {
        int index = 0;
        int op1 = 0, op2 = 0;
        int array = 0;
        const Instrument* instrument = nullptr;
        int instrumentVoice = 0;
        Channel* channel = nullptr;
        int key = 0;
        int note = 0;
        unsigned freq = 0;
        int noteVolume = 0;
        int carVolume = 0;
        int modVolume = 0;
        int regPan = 0;
        int priority = 0;
    };

    static constexpr int kInstruments = 128;
    static constexpr int kPercussion = 47;
    static constexpr int kChipVoices = 9;

    void write(int reg, int value)
    {
        chip_->write(static_cast<std::uint16_t>(reg), static_cast<std::uint8_t>(value));
    }
    void initRegisters();
    Channel& channelFor(int midiChannel);
    Voice* freeVoice();
    void releaseVoice(int index);
    void replaceExistingVoice();
    void loadOperator(int op, const Operator& data, bool maxLevel, int& volume);
    void setInstrument(Voice& v, const Instrument* instrument, int instrumentVoice);
    void setVolume(Voice& v, int volume);
    void setPan(Voice& v, int pan);
    void keyOff(Voice& v);
    unsigned frequencyFor(const Voice& v) const;
    void updateFrequency(Voice& v);
    void keyOn(Channel& channel, const Instrument* instrument, int instrumentVoice, int note,
               int key, int volume);
    void setChannelVolume(Channel& channel, int volume, bool clipStart);
    void channelVolume(int channel, int volume);
    void channelPan(int channel, int pan);
    void allNotesOff(int channel);

    // The emulators (made here, on the main CPU) and the one playing.
    std::unique_ptr<OplChip> exact_ = makeNukedChip();
    std::unique_ptr<OplChip> fast_ = makeDbOplChip();
    OplChip* chip_ = exact_.get();
    Instrument instruments_[kInstruments + kPercussion]{};
    bool haveBank_ = false;
    bool opl3_ = false;
    int voiceCount_ = kChipVoices;
    Voice voices_[kChipVoices * 2]{};
    Voice* freeList_[kChipVoices * 2]{};
    Voice* allocatedList_[kChipVoices * 2]{};
    int freeCount_ = 0;
    int allocatedCount_ = 0;
    Channel channels_[kChannels]{};
    int musicVolume_ = 64;
    int startMusicVolume_ = 64;
};

} // namespace engine::audio
