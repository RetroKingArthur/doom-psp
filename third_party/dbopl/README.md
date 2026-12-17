# DBOPL (vendored)

DOSBox's emulator of the Yamaha YMF262 (OPL3) and YM3812 (OPL2), in C: the
music's FM chip, the fast choice (SETTINGS: SOUND, OPL EMULATOR: FAST). Less
exact than Nuked OPL3 (third_party/nuked-opl3, the default), and several
times cheaper.

- Source: Chocolate Doom 2.2.1, `opl/dbopl.c` and `opl/dbopl.h`
  (https://github.com/chocolate-doom/chocolate-doom, tag chocolate-doom-2.2.1),
  Simon Howard's C port of DOSBox's `src/hardware/dbopl.cpp` r3635
- Copyright (C) 2002-2010 The DOSBox Team; GNU General Public License 2 or
  later, see `COPYING`
- As that release has them.

Used by `src/engine/sound/audio/OplChip.cpp`. Its tables are made once
(`DBOPL_InitTables`: `pow`, `sin`) on the main CPU; what it runs on the
PSP's Media Engine is integer arithmetic.
