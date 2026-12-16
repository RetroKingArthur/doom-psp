# DMXOPL3 (vendored)

An instrument bank for Doom's OPL music (a GENMIDI), made for the OPL3 and
modelled on the Roland Sound Canvas: SETTINGS: SOUND, MUSIC PLAYED ON:
DMXOPL3 (the OPL3 with these instruments in place of the game's own; a mod
with a GENMIDI of its own keeps it).

- Source: https://github.com/sneakernets/DMXOPL, branch DMXOPL3, commit e83c144:
  `GENMIDI - Vanilla.op2` (the variant for Doom's own DMX driver, which
  OplSynth reproduces)
- By sneakernets and contributors, MIT License, see `LICENSE`. Credit:
  "DMXOPL3", as its author asks.
- `dmxopl3.h`: the bank as a C array, made by `tools/make_dmxopl.py` in the dev
  repository.
