// SPDX-License-Identifier: GPL-2.0-or-later
//
// Doom's OPL music driver; see OplSynth.h. Ported from Chocolate Doom's
// i_oplmusic.c, Copyright(C) 1993-1996 Id Software, Inc. and
// Copyright(C) 2005-2014 Simon Howard.
#include "sound/audio/OplSynth.h"

#include <cstring>

namespace engine::audio {

namespace {

// OPL registers.
constexpr int kRegWaveformEnable = 0x01;
constexpr int kRegTimerCtrl = 0x04;
constexpr int kRegFmMode = 0x08;
constexpr int kRegNew = 0x105;
constexpr int kRegsTremolo = 0x20;
constexpr int kRegsLevel = 0x40;
constexpr int kRegsAttack = 0x60;
constexpr int kRegsSustain = 0x80;
constexpr int kRegsWaveform = 0xE0;
constexpr int kRegsFreq1 = 0xA0;
constexpr int kRegsFreq2 = 0xB0;
constexpr int kRegsFeedback = 0xC0;
constexpr int kOperators = 21;

constexpr std::uint16_t kFlagFixed = 0x0001;
constexpr std::uint16_t kFlagDoubleVoice = 0x0004;
constexpr int kPercussionChannel = 9;
constexpr int kFirstPercussionKey = 35;
constexpr int kLastPercussionKey = 81;

constexpr int kVoiceOperators[2][9] = {
    {0x00, 0x01, 0x02, 0x08, 0x09, 0x0a, 0x10, 0x11, 0x12},
    {0x03, 0x04, 0x05, 0x0b, 0x0c, 0x0d, 0x13, 0x14, 0x15},
};

// The frequency register value of each note in 1/32 semitones (the first
// 284 the lowest notes; then one octave, repeated with the octave bits),
// and DMX's curve from a MIDI volume to the chip's level: both Doom's own.
constexpr std::uint16_t kFrequencyCurve[] = {
    307,  307,  308,  308,  309,  310,  310,  311,  311,  312,  312,  313, 313, 314, 315,  315,
    316,  316,  317,  317,  318,  319,  319,  320,  320,  321,  322,  322, 323, 323, 324,  324,
    325,  326,  326,  327,  327,  328,  329,  329,  330,  330,  331,  332, 332, 333, 333,  334,
    335,  335,  336,  336,  337,  338,  338,  339,  339,  340,  341,  341, 342, 343, 343,  344,
    344,  345,  346,  346,  347,  347,  348,  349,  349,  350,  351,  351, 352, 353, 353,  354,
    354,  355,  356,  356,  357,  358,  358,  359,  360,  360,  361,  362, 362, 363, 364,  364,
    365,  366,  366,  367,  368,  368,  369,  370,  370,  371,  372,  372, 373, 374, 374,  375,
    376,  376,  377,  378,  378,  379,  380,  380,  381,  382,  382,  383, 384, 385, 385,  386,
    387,  387,  388,  389,  389,  390,  391,  392,  392,  393,  394,  394, 395, 396, 397,  397,
    398,  399,  399,  400,  401,  402,  402,  403,  404,  404,  405,  406, 407, 407, 408,  409,
    410,  410,  411,  412,  413,  413,  414,  415,  416,  416,  417,  418, 419, 419, 420,  421,
    422,  422,  423,  424,  425,  425,  426,  427,  428,  429,  429,  430, 431, 432, 432,  433,
    434,  435,  436,  436,  437,  438,  439,  440,  440,  441,  442,  443, 444, 444, 445,  446,
    447,  448,  448,  449,  450,  451,  452,  452,  453,  454,  455,  456, 457, 457, 458,  459,
    460,  461,  462,  462,  463,  464,  465,  466,  467,  467,  468,  469, 470, 471, 472,  472,
    473,  474,  475,  476,  477,  478,  478,  479,  480,  481,  482,  483, 484, 485, 485,  486,
    487,  488,  489,  490,  491,  492,  493,  493,  494,  495,  496,  497, 498, 499, 500,  501,
    502,  502,  503,  504,  505,  506,  507,  508,  509,  510,  511,  512, 513, 513, 514,  515,
    516,  517,  518,  519,  520,  521,  522,  523,  524,  525,  526,  527, 528, 528, 529,  530,
    531,  532,  533,  534,  535,  536,  537,  538,  539,  540,  541,  542, 543, 544, 545,  546,
    547,  548,  549,  550,  551,  552,  553,  554,  555,  556,  557,  558, 559, 560, 561,  562,
    563,  564,  565,  566,  567,  568,  569,  570,  571,  572,  573,  574, 575, 576, 577,  578,
    580,  581,  582,  583,  584,  585,  586,  587,  588,  589,  590,  591, 592, 593, 594,  595,
    596,  598,  599,  600,  601,  602,  603,  604,  605,  606,  607,  608, 610, 611, 612,  613,
    614,  615,  616,  617,  618,  620,  621,  622,  623,  624,  625,  626, 627, 629, 630,  631,
    632,  633,  634,  635,  637,  638,  639,  640,  641,  642,  644,  645, 646, 647, 648,  649,
    651,  652,  653,  654,  655,  656,  658,  659,  660,  661,  662,  664, 665, 666, 667,  668,
    670,  671,  672,  673,  674,  676,  677,  678,  679,  681,  682,  683, 684, 686, 687,  688,
    689,  690,  692,  693,  694,  695,  697,  698,  699,  701,  702,  703, 704, 706, 707,  708,
    709,  711,  712,  713,  715,  716,  717,  718,  720,  721,  722,  724, 725, 726, 728,  729,
    730,  732,  733,  734,  736,  737,  738,  740,  741,  742,  744,  745, 746, 748, 749,  750,
    752,  753,  754,  756,  757,  758,  760,  761,  763,  764,  765,  767, 768, 770, 771,  772,
    774,  775,  777,  778,  779,  781,  782,  784,  785,  786,  788,  789, 791, 792, 794,  795,
    796,  798,  799,  801,  802,  804,  805,  807,  808,  809,  811,  812, 814, 815, 817,  818,
    820,  821,  823,  824,  826,  827,  829,  830,  832,  833,  835,  836, 838, 839, 841,  842,
    844,  845,  847,  848,  850,  851,  853,  855,  856,  858,  859,  861, 862, 864, 865,  867,
    869,  870,  872,  873,  875,  876,  878,  880,  881,  883,  884,  886, 888, 889, 891,  892,
    894,  896,  897,  899,  900,  902,  904,  905,  907,  909,  910,  912, 914, 915, 917,  919,
    920,  922,  924,  925,  927,  929,  930,  932,  934,  935,  937,  939, 940, 942, 944,  945,
    947,  949,  951,  952,  954,  956,  957,  959,  961,  963,  964,  966, 968, 970, 971,  973,
    975,  977,  978,  980,  982,  984,  986,  987,  989,  991,  993,  995, 996, 998, 1000, 1002,
    1004, 1005, 1007, 1009, 1011, 1013, 1014, 1016, 1018, 1020, 1022, 876,
};

constexpr std::uint8_t kVolumeMapping[128] = {
    0,   1,   3,   5,   6,   8,   10,  11,  13,  14,  16,  17,  19,  20,  22,  23,  25,  26,  27,
    29,  30,  32,  33,  34,  36,  37,  39,  41,  43,  45,  47,  49,  50,  52,  54,  55,  57,  59,
    60,  61,  63,  64,  66,  67,  68,  69,  71,  72,  73,  74,  75,  76,  77,  79,  80,  81,  82,
    83,  84,  84,  85,  86,  87,  88,  89,  90,  91,  92,  92,  93,  94,  95,  96,  96,  97,  98,
    99,  99,  100, 101, 101, 102, 103, 103, 104, 105, 105, 106, 107, 107, 108, 109, 109, 110, 110,
    111, 112, 112, 113, 113, 114, 114, 115, 115, 116, 117, 117, 118, 118, 119, 119, 120, 120, 121,
    121, 122, 122, 123, 123, 123, 124, 124, 125, 125, 126, 126, 127, 127,
};

constexpr std::size_t kGenmidiHeader = 8; // "#OPL_II#"
constexpr std::size_t kInstrumentBytes = 36;

} // namespace

void OplSynth::reset(bool opl3, int sampleRate)
{
    OPL3_Reset(&chip_, static_cast<std::uint32_t>(sampleRate));
    opl3_ = opl3;
    voiceCount_ = opl3 ? kChipVoices * 2 : kChipVoices;
    initRegisters();

    freeCount_ = voiceCount_;
    allocatedCount_ = 0;
    for (int i = 0; i < voiceCount_; ++i) {
        Voice& v = voices_[i];
        v = Voice{};
        v.index = i % kChipVoices;
        v.op1 = kVoiceOperators[0][i % kChipVoices];
        v.op2 = kVoiceOperators[1][i % kChipVoices];
        v.array = (i / kChipVoices) << 8;
        freeList_[i] = &v;
    }
    startSong();
}

// As Doom sets the chip up (writing some registers that do not exist,
// and the <= on purpose: Doom does so).
void OplSynth::initRegisters()
{
    for (int bank = 0; bank < (opl3_ ? 2 : 1); ++bank) {
        const int high = bank << 8;
        if (bank == 1)
            write(kRegNew, 0x01);
        for (int r = kRegsLevel; r <= kRegsLevel + kOperators; ++r)
            write(r | high, 0x3f);
        for (int r = kRegsAttack; r <= kRegsWaveform + kOperators; ++r)
            write(r | high, 0x00);
        for (int r = 1; r < kRegsLevel; ++r)
            write(r | high, 0x00);
        if (bank == 0) {
            write(kRegTimerCtrl, 0x60); // reset both timers
            write(kRegTimerCtrl, 0x80); // and enable interrupts
            write(kRegWaveformEnable, 0x20);
        }
    }
    write(kRegFmMode, 0x40); // keyboard split
    if (opl3_)
        write(kRegNew, 0x01);
}

bool OplSynth::setBank(const std::uint8_t* genmidi, std::size_t length)
{
    // (DMX does not check the header; a bank this short is no bank.)
    if (!genmidi || length < kGenmidiHeader + kInstrumentBytes * (kInstruments + kPercussion)) {
        haveBank_ = false;
        return false;
    }
    auto op = [](const std::uint8_t* p) { return Operator{p[0], p[1], p[2], p[3], p[4], p[5]}; };
    for (int i = 0; i < kInstruments + kPercussion; ++i) {
        const std::uint8_t* p = genmidi + kGenmidiHeader + i * kInstrumentBytes;
        Instrument& ins = instruments_[i];
        ins.flags = static_cast<std::uint16_t>(p[0] | (p[1] << 8));
        ins.fineTuning = p[2];
        ins.fixedNote = p[3];
        for (int v = 0; v < 2; ++v) {
            const std::uint8_t* d = p + 4 + v * 16;
            ins.voices[v].modulator = op(d);
            ins.voices[v].feedback = d[6];
            ins.voices[v].carrier = op(d + 7);
            ins.voices[v].baseNoteOffset = static_cast<std::int16_t>(d[14] | (d[15] << 8));
        }
    }
    haveBank_ = true;
    startSong();
    return true;
}

void OplSynth::startSong()
{
    startMusicVolume_ = musicVolume_;
    for (Channel& c : channels_) {
        c.instrument = &instruments_[0];
        c.volumeBase = 100;
        c.volume = musicVolume_ < c.volumeBase ? musicVolume_ : c.volumeBase;
        c.pan = 0x30;
        c.bend = 0;
    }
}

void OplSynth::releaseAll()
{
    // (Doom: all notes off on every channel; each voice in use is let go.)
    while (allocatedCount_ > 0)
        releaseVoice(0);
}

void OplSynth::pauseNotes()
{
    for (int i = 0; i < voiceCount_; ++i) {
        Voice& v = voices_[i];
        if (v.channel && v.instrument < &instruments_[kInstruments])
            keyOff(v);
    }
}

// MIDI numbers percussion 9, DMX (working on MUS) 15: its channels are
// kept in MUS order, which matters when a voice is taken from the highest.
OplSynth::Channel& OplSynth::channelFor(int midiChannel)
{
    const int c = midiChannel == 9 ? 15 : midiChannel == 15 ? 9 : midiChannel;
    return channels_[c & 15];
}

OplSynth::Voice* OplSynth::freeVoice()
{
    if (freeCount_ == 0)
        return nullptr;
    Voice* result = freeList_[0];
    --freeCount_;
    for (int i = 0; i < freeCount_; ++i)
        freeList_[i] = freeList_[i + 1];
    allocatedList_[allocatedCount_++] = result;
    return result;
}

void OplSynth::releaseVoice(int index)
{
    if (index >= allocatedCount_)
        return;
    Voice* v = allocatedList_[index];
    keyOff(*v);
    v->channel = nullptr;
    v->note = 0;
    --allocatedCount_;
    for (int i = index; i < allocatedCount_; ++i)
        allocatedList_[i] = allocatedList_[i + 1];
    // To the end of the free list: as Doom does.
    freeList_[freeCount_++] = v;
}

// All voices busy: one is given up for the new note. A second voice of a
// double-voice instrument goes first; lower channels are never given up
// for higher ones.
void OplSynth::replaceExistingVoice()
{
    int result = 0;
    for (int i = 0; i < allocatedCount_; ++i) {
        if (allocatedList_[i]->instrumentVoice != 0 ||
            allocatedList_[i]->channel >= allocatedList_[result]->channel)
            result = i;
    }
    releaseVoice(result);
}

void OplSynth::loadOperator(int op, const Operator& data, bool maxLevel, int& volume)
{
    // Scale and level share the level register; a carrier starts silent.
    const int level = data.scale | (maxLevel ? 0x3f : data.level);
    volume = level;
    write(kRegsLevel + op, level);
    write(kRegsTremolo + op, data.tremolo);
    write(kRegsAttack + op, data.attack);
    write(kRegsSustain + op, data.sustain);
    write(kRegsWaveform + op, data.waveform);
}

void OplSynth::setInstrument(Voice& v, const Instrument* instrument, int instrumentVoice)
{
    if (v.instrument == instrument && v.instrumentVoice == instrumentVoice)
        return;
    v.instrument = instrument;
    v.instrumentVoice = instrumentVoice;
    const VoiceData& data = instrument->voices[instrumentVoice];
    const bool modulating = (data.feedback & 0x01) == 0;
    // The second operator first, as Doom: the carrier (and, added rather
    // than modulating, the modulator) silent until setVolume.
    loadOperator(v.op2 | v.array, data.carrier, true, v.carVolume);
    loadOperator(v.op1 | v.array, data.modulator, !modulating, v.modVolume);
    write((kRegsFeedback + v.index) | v.array, data.feedback | v.regPan);
    v.priority = 0x0f - (data.carrier.attack >> 4) + 0x0f - (data.carrier.sustain & 0x0f);
}

void OplSynth::setVolume(Voice& v, int volume)
{
    v.noteVolume = volume;
    const VoiceData& data = v.instrument->voices[v.instrumentVoice];
    const int midiVolume = 2 * (kVolumeMapping[v.channel->volume & 127] + 1);
    const int fullVolume = (kVolumeMapping[v.noteVolume & 127] * midiVolume) >> 9;
    const int carVolume = 0x3f - fullVolume;
    if (carVolume == (v.carVolume & 0x3f))
        return;
    v.carVolume = carVolume | (v.carVolume & 0xc0);
    write((kRegsLevel + v.op2) | v.array, v.carVolume);
    // Added rather than modulating: the modulator follows the volume too.
    if ((data.feedback & 0x01) != 0 && data.modulator.level != 0x3f) {
        int modVolume = data.modulator.level;
        if (modVolume < carVolume)
            modVolume = carVolume;
        modVolume |= v.modVolume & 0xc0;
        if (modVolume != v.modVolume) {
            v.modVolume = modVolume;
            write((kRegsLevel + v.op1) | v.array, modVolume | (data.modulator.scale & 0xc0));
        }
    }
}

void OplSynth::setPan(Voice& v, int pan)
{
    v.regPan = pan;
    const VoiceData& data = v.instrument->voices[v.instrumentVoice];
    write((kRegsFeedback + v.index) | v.array, data.feedback | pan);
}

void OplSynth::keyOff(Voice& v)
{
    write((kRegsFreq2 + v.index) | v.array, static_cast<int>(v.freq >> 8));
}

unsigned OplSynth::frequencyFor(const Voice& v) const
{
    const VoiceData& data = v.instrument->voices[v.instrumentVoice];
    int note = v.note;
    if ((v.instrument->flags & kFlagFixed) == 0)
        note += data.baseNoteOffset;
    while (note < 0)
        note += 12;
    while (note > 95)
        note -= 12;
    int index = 64 + 32 * note + v.channel->bend;
    // A double-voice instrument's second voice: its fine tuning.
    if (v.instrumentVoice != 0)
        index += (v.instrument->fineTuning / 2) - 64;
    if (index < 0)
        index = 0;
    if (index < 284)
        return kFrequencyCurve[index];
    const int sub = (index - 284) % (12 * 32);
    int octave = (index - 284) / (12 * 32);
    if (octave >= 7)
        octave = 7;
    return kFrequencyCurve[sub + 284] | (static_cast<unsigned>(octave) << 10);
}

void OplSynth::updateFrequency(Voice& v)
{
    const unsigned freq = frequencyFor(v);
    if (v.freq == freq)
        return;
    write((kRegsFreq1 + v.index) | v.array, static_cast<int>(freq & 0xff));
    write((kRegsFreq2 + v.index) | v.array, static_cast<int>((freq >> 8) | 0x20));
    v.freq = freq;
}

void OplSynth::keyOn(Channel& channel, const Instrument* instrument, int instrumentVoice, int note,
                     int key, int volume)
{
    Voice* v = freeVoice();
    if (!v)
        return;
    v->channel = &channel;
    v->key = key;
    v->note = (instrument->flags & kFlagFixed) != 0 ? instrument->fixedNote : note;
    v->regPan = channel.pan;
    setInstrument(*v, instrument, instrumentVoice);
    setVolume(*v, volume);
    v->freq = 0;
    updateFrequency(*v);
}

void OplSynth::noteOn(int midiChannel, int key, int velocity)
{
    if (!haveBank_)
        return;
    if (velocity <= 0) { // a key on at volume 0: a key off (AV.wad's tracks)
        noteOff(midiChannel, key);
        return;
    }
    Channel& channel = channelFor(midiChannel);
    const Instrument* instrument;
    int note = key;
    if (midiChannel == kPercussionChannel) {
        if (key < kFirstPercussionKey || key > kLastPercussionKey)
            return;
        instrument = &instruments_[kInstruments + key - kFirstPercussionKey];
        note = 60;
    } else {
        instrument = channel.instrument;
    }
    const bool doubleVoice = (instrument->flags & kFlagDoubleVoice) != 0;
    if (freeCount_ == 0)
        replaceExistingVoice();
    keyOn(channel, instrument, 0, note, key, velocity);
    if (doubleVoice)
        keyOn(channel, instrument, 1, note, key, velocity);
}

void OplSynth::noteOff(int midiChannel, int key)
{
    Channel* channel = &channelFor(midiChannel);
    for (int i = 0; i < allocatedCount_; ++i) {
        if (allocatedList_[i]->channel == channel && allocatedList_[i]->key == key) {
            releaseVoice(i);
            --i;
        }
    }
}

void OplSynth::programChange(int midiChannel, int program)
{
    channelFor(midiChannel).instrument = &instruments_[program & 127];
}

void OplSynth::setChannelVolume(Channel& channel, int volume, bool clipStart)
{
    channel.volumeBase = volume;
    if (volume > musicVolume_)
        volume = musicVolume_;
    if (clipStart && volume > startMusicVolume_)
        volume = startMusicVolume_;
    channel.volume = volume;
    for (int i = 0; i < voiceCount_; ++i) {
        if (voices_[i].channel == &channel)
            setVolume(voices_[i], voices_[i].noteVolume);
    }
}

void OplSynth::channelVolume(int midiChannel, int volume)
{
    setChannelVolume(channelFor(midiChannel), volume & 127, true);
}

void OplSynth::setMusicVolume(int volume)
{
    volume *= 8; // (DMX's 0..127)
    if (volume == musicVolume_)
        return;
    musicVolume_ = volume;
    for (int i = 0; i < kChannels; ++i)
        setChannelVolume(channels_[i], i == 15 ? volume : channels_[i].volumeBase, false);
}

void OplSynth::channelPan(int midiChannel, int pan)
{
    if (!opl3_)
        return;
    Channel& channel = channelFor(midiChannel);
    // DMX has the sides the wrong way round; kept, as Doom sounded.
    const int regPan = pan >= 96 ? 0x10 : pan <= 48 ? 0x20 : 0x30;
    if (channel.pan == regPan)
        return;
    channel.pan = regPan;
    for (int i = 0; i < voiceCount_; ++i) {
        if (voices_[i].channel == &channel)
            setPan(voices_[i], regPan);
    }
}

void OplSynth::pitchBend(int midiChannel, int value14)
{
    const int msb = (value14 >> 7) & 127; // (Doom reads only these)
    Channel* channel = &channelFor(midiChannel);
    channel->bend = msb - 64;
    // The bent voices go to the end of the list (they are given up last).
    Voice* bent[kChipVoices * 2];
    Voice* others[kChipVoices * 2];
    int bentCount = 0;
    int otherCount = 0;
    for (int i = 0; i < allocatedCount_; ++i) {
        if (allocatedList_[i]->channel == channel) {
            updateFrequency(*allocatedList_[i]);
            bent[bentCount++] = allocatedList_[i];
        } else {
            others[otherCount++] = allocatedList_[i];
        }
    }
    for (int i = 0; i < otherCount; ++i)
        allocatedList_[i] = others[i];
    for (int i = 0; i < bentCount; ++i)
        allocatedList_[otherCount + i] = bent[i];
}

void OplSynth::allNotesOff(int midiChannel)
{
    Channel* channel = &channelFor(midiChannel);
    for (int i = 0; i < allocatedCount_; ++i) {
        if (allocatedList_[i]->channel == channel) {
            releaseVoice(i);
            --i;
        }
    }
}

// As Doom's DMX: the volume, the pan (OPL3) and all notes off; the rest
// does nothing on the chip.
void OplSynth::controller(int midiChannel, int number, int value)
{
    if (number == 7)
        channelVolume(midiChannel, value);
    else if (number == 10)
        channelPan(midiChannel, value);
    else if (number == 123)
        allNotesOff(midiChannel);
}

void OplSynth::render(std::int16_t* out, std::size_t frames)
{
    for (std::size_t i = 0; i < frames; ++i, out += 2)
        OPL3_GenerateResampled(&chip_, out);
}

} // namespace engine::audio
