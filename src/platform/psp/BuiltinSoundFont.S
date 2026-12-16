// The SoundFont built into the game (third_party/sonifont: SoniFont by
// NitroShoe, CC BY 4.0): platform::Audio::builtinSoundFont().
    .section .rodata
    .balign 64
    .global g_builtinSoundFont
g_builtinSoundFont:
    .incbin "SoniFont.sf2"
    .global g_builtinSoundFontEnd
g_builtinSoundFontEnd:
