# Nuked OPL3 (vendored)

An emulator of the Yamaha YMF262 (OPL3) FM chip, exact to the chip's own
logic: the music, as DOS played it on a Sound Blaster.

- Source: https://github.com/nukeykt/Nuked-OPL3
- Commit: 267ec68 (version 1.8)
- Author: Nuke.YKT, GNU Lesser General Public License 2.1 or later, see `LICENSE`
- Only `opl3.c` and `opl3.h`, as upstream wrote them.

Built by the top-level `CMakeLists.txt` into the engine
(`src/engine/sound/audio/OplDriver`, Doom's music driver, plays on it).
It renders on the PSP's Media Engine: the code it runs there
(`OPL3_GenerateResampled`) is plain integer arithmetic.
