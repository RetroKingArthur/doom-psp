#!/bin/bash
# The release zip: extracted at the top of a Memory Stick, it puts the game in
# place.
#
#   PSP/GAME/DOOM/EBOOT.PBP
#   PSP/GAME/DOOM/WADS/SOUNDFONTS/README.txt   (where SoundFonts come from)
#   PSP/GAME/DOOM/WADS/SOUNDFONTS/<extra>      (SOUNDFONTS=..., with their credits)
#
# Usage: tools/release_zip.sh <version> [EBOOT.PBP] [output folder]
#   SOUNDFONTS="a.sf2 a-CREDITS.txt ..."  more files for that folder: only ones
#   whose license allows sharing them, each with its credit and license text.
set -euo pipefail

version=${1:?usage: release_zip.sh <version> [EBOOT.PBP] [output folder]}
eboot=${2:-build/EBOOT.PBP}
out=${3:-.}
[ -f "$eboot" ] || { echo "no EBOOT at $eboot" >&2; exit 1; }

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
game="$stage/PSP/GAME/DOOM"
mkdir -p "$game/WADS/SOUNDFONTS"
cp "$eboot" "$game/EBOOT.PBP"
cat > "$game/WADS/SOUNDFONTS/README.txt" <<'EOF'
SoundFonts (.sf2) and OPL instrument banks (.op2) for DOOM for PSP go here.

The game has one SoundFont built in: HL1MGM by strixSF2 and Yingchunsoul
(public domain).
Choose another in SETTINGS > SOUND, MUSIC. Keep them small: the PSP holds
the whole file in memory (about 15 MB on a PSP-2000 or later, less on a
PSP-1000).

Where to find more: https://musical-artifacts.com/artifacts?formats=sf2 and
https://www.polyphone.io/en/soundfonts ("General MIDI" ones; check each one's
license). Copy them here by cable, or over Wi-Fi: OPTIONS > GET MODS > ADD MODS.

.op2 banks (GENMIDI files) show up under SETTINGS > SOUND, MUSIC too.
EOF
for f in ${SOUNDFONTS:-}; do
    cp "$f" "$game/WADS/SOUNDFONTS/"
done
# (No macOS extras: ._ files, .DS_Store.)
find "$stage" \( -name '._*' -o -name .DS_Store \) -delete

zip="$(cd "$out" && pwd)/DOOM-for-PSP-$version.zip"
rm -f "$zip"
(cd "$stage" && COPYFILE_DISABLE=1 zip -qrX "$zip" PSP)
unzip -l "$zip"
echo "made $zip"
