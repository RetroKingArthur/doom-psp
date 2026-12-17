// The SoundFont built into the game (CMakeLists.txt's BUILTIN_SOUNDFONT; as
// released SoniFont by NitroShoe, CC BY 4.0: third_party/sonifont):
// platform::Audio::builtinSoundFont().
    .section .rodata
    .balign 64
    .global g_builtinSoundFont
g_builtinSoundFont:
    .incbin BUILTIN_SOUNDFONT
    .global g_builtinSoundFontEnd
g_builtinSoundFontEnd:
