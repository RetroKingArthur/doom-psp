// The SoundFont built into the game (CMakeLists.txt's BUILTIN_SOUNDFONT; as
// released HL1MGM by strixSF2 and Yingchunsoul: third_party/hl1mgm):
// platform::Audio::builtinSoundFont().
    .section .rodata
    .balign 64
    .global g_builtinSoundFont
g_builtinSoundFont:
    .incbin BUILTIN_SOUNDFONT
    .global g_builtinSoundFontEnd
g_builtinSoundFontEnd:
