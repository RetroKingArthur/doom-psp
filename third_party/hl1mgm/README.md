# HL1MGM (vendored)

The SoundFont built into the game (SETTINGS: SOUND, MUSIC, the default):
General MIDI in 1 MB.

- `HL1MGM.sf2`, version 0.9.1 (Release Candidate 2), 4 August 2021, as
  released, unchanged (MD5 3d9af826c856208ce54da91bceef467e).
- By strixSF2 and Yingchunsoul (Stardream Studios), based on Yingchunsoul's
  2MGM.
- License, as the file itself has it (its copyright field): "2021 Stardream
  Studios (strixSF2, Yingchunsoul). Public Domain."
- Its samples, as the file has it: "Samples from VCSL, FreePats, Iowa and
  OSDK. Others are self-made by Yingchunsoul using "ReVintage Technology".
  Mixed to mono and modifications made by strixSF2 for 1MB Soundcards."

Built into the EBOOT by `src/platform/psp/BuiltinSoundFont.S` (`.incbin`); the
game plays its samples where they are (SoundFontSynth::loadInPlace). Another
one can be built in its place: CMakeLists.txt, BUILTIN_SOUNDFONT.
