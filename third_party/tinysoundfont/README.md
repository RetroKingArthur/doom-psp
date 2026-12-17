# TinySoundFont (vendored)

A SoundFont 2 (.sf2) synthesizer in one header: the music on recorded
instruments, General MIDI.

- Source: https://github.com/schellingb/TinySoundFont
- Commit: a3621a1 (v0.9)
- Author: Bernhard Schelling (based on SFZero by Steve Folta), MIT License, see `LICENSE`
- Only `tsf.h` (the MIDI file reader, `tml.h`, is not used: the engine reads
  scores itself).

Used by `src/engine/sound/audio/SoundFontSynth.cpp`, which gives it its own
memory and maths (see there). It renders on the PSP's Media Engine, so
`tsf.h` has these local changes (made by `tools/patch_tsf.py` in the dev
repository, from upstream's file):

- The samples are kept 16-bit, as the file has them (swapped on a big-endian
  machine; upstream converts them
  to floats: twice the memory).
- A voice's play position is a whole sample and a fraction, in integers (upstream: a
  double counted from the start of all the samples; single precision would
  lose the fraction).
- `tsf_voice_render` rewritten for these, interleaved stereo only: a cubic
  through four samples (upstream: a line between two), in whole numbers with
  a table of its weights; where no loop point or end is near, in a shorter
  loop. A note let go of and too quiet to be heard is over.
- A note past the limit: the one least heard fades out for it, in a hundredth
  of a second (upstream cuts off the one furthest into its release).
- A hook (`TSF_SAMPLES_IN_PLACE`) to use the samples where they already are,
  for a SoundFont built into the program, rather than copy them.
- Single precision throughout: `double` is `float`, and so are its constants
  (the PSP's FPU has no double precision; doubles run in software).
