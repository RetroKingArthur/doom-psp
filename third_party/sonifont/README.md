# SoniFont (vendored)

The SoundFont built into the game (SETTINGS: SOUND, MUSIC: SOUNDFONT, the
default): General MIDI, all 128 instruments and a drum kit, in 2 MB.

- Source: https://github.com/nitro-shoe/sonifont, release v1.1 (`SoniFont.sf2`)
- By NitroShoe, from freely licensed SONiVOX soundfonts. Creative Commons
  Attribution 4.0 International: https://creativecommons.org/licenses/by/4.0/
  (the credit: "SoniFont by NitroShoe")
- As released, unchanged.

Built into the EBOOT by `src/platform/psp/BuiltinSoundFont.S` (`.incbin`); the
game plays its samples where they are (SoundFontSynth::loadInPlace).
