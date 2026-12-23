# DOOM for PSP

DOOM for the Sony PSP with custom firmware. It plays DOOM, DOOM II, Final DOOM, Freedoom and
the 2024 re-release with Legacy of Rust, along with many community mods. The PSP's graphics
hardware draws the 3D view. Up to four players can play online, with other PSPs or with PC
players on Chocolate Doom.

This repository contains no game files. Use the WADs from your own copy of DOOM, or
[Freedoom](https://freedoom.github.io/), a complete game that's free.

## What it does

- **Every release works as copied:** the original and Ultimate DOOM, DOOM II, Final DOOM, the
  Steam and GOG versions, the BFG Edition, the Unity port and the 2024 re-release (a game owned
  in several is one row: CLASSIC, BFG or ID24). The official
  add-ons are maps for their game, on its MAPS page: No Rest for the Living, Legacy of Rust and
  the Master Levels on DOOM II's, SIGIL and SIGIL II on DOOM's.
- **A launcher:** it finds your WADs, works out which game each one is, and lists them with
  their title pictures. A game's INFO shows the levels you have finished, and puts a level
  pack or gameplay mods on it; the level, skill and cheats are in the game's OPTIONS.
- **Your own games:** OPTIONS > MY GAMES makes one: a game, a level pack, mods, a name, and
  the tab it is listed in (a game's, such as DOOM II, or a new one of yours). It plays as that
  game with that pack and those mods, with the same saves. Its BACKGROUND in the launcher: its
  game's title, another game's or a pack's, or a PNG of yours in `PSP/PSPDOOM/backgrounds/`.
- **Smooth 3D:** the world is drawn at the PSP's full resolution, with lighting that fades
  smoothly with distance. Choose 4:3, WIDE, NATIVE (the PSP's own 480x272 pixels, sharp, not
  scaled) or FULL, and 35 or 60 frames a second; GAMMA brightens a darker screen (the
  PSP-1000's). On a big level, AUTO keeps the frame rate you choose: lower detail, then a
  shorter DRAW DISTANCE, while it is slow. The original 1993 renderer is one switch away.
- **Music and sound:** SETTINGS > SOUND > MUSIC. The built-in SoundFont (HL1MGM), General MIDI on
  recorded instruments; OPL2, the Sound Blaster's FM chip played the way DOOM played it; or
  DMXOPL3, the OPL3 with DMXOPL3's instruments. Any `.sf2` SoundFont or `.op2` OPL bank you put
  in `WADS/SOUNDFONTS/` joins them, for example
  [NitroShoe's Roland SC-55](https://github.com/nitro-shoe/sc-55-soundfont/releases/latest);
  keep them small, the PSP holds the whole file in memory. A reverb you can set (amount, room
  size, brightness). Sound effects are in stereo, loud fights turned down smoothly rather than
  crackling.
- **Online, 2 to 4 players:** co-op, deathmatch or altdeath, over ad-hoc, Wi-Fi or the
  internet. Chocolate Doom and Crispy Doom players can join your games, and you can join
  theirs. The INTERNET tab lists public servers. Press Circle on a game in the launcher to
  open ONLINE.
- **Deathmatch bots:** up to three, from EASY to NIGHTMARE, offline or in online games.
- **Modern mods:** level packs made for Boom and MBF21, with their patches, episodes, music
  and endings, and gameplay mods such as Crispy n Brutal. Combine them: Scythe's levels with
  Crispy n Brutal's weapons. Mods made only for GZDoom or ZDoom are listed greyed.
- **Mods over Wi-Fi:** OPTIONS > GET MODS browses, searches and fetches the idgames archive on
  the PSP itself, with pictures and reviews; SELECT filters level packs from gameplay mods. ADD MODS takes your own from a browser on the same
  network, no cable.
- **Screenshots:** a short press of the sound button saves one to the PSP's Photo. OPTIONS >
  GALLERY shows them.
- **Saves the PSP way:** each game, and each game with a level pack or mods, keeps its own
  slots in the XMB's Saved Data, with its title screen as the icon.

## Screenshots

| | | |
|---|---|---|
| ![The game list](docs/img/shots/launcher-list.png) | ![A game's details](docs/img/shots/launcher-details.png) | ![Each skill's finished levels](docs/img/shots/launcher-levels.png) |
| ![Freedoom: Phase 2, MAP01](docs/img/shots/game-phase2.png) | ![Freedoom: Phase 1 in WIDE](docs/img/shots/game-outdoors.png) | ![Freedoom: Phase 1, E2M1](docs/img/shots/game-e2m1.png) |
| ![Setting up an offline game with bots](docs/img/shots/host-bots.png) | ![A bot opens fire in FreeDM](docs/img/shots/bots-deathmatch.png) | ![Key bindings](docs/img/shots/key-bindings.png) |

All screenshots are of Freedoom.

## How to install

You need a PSP with **ARK-4, ARK-5 or PRO** custom firmware: the game's sound uses its kernel
bridge. On other custom firmware the game plays without sound.

1. Download the zip from the [Releases page](../../releases/latest).
2. Extract it at the top of your Memory Stick, or a PSP Go's internal storage: it puts
   `PSP/GAME/DOOM/EBOOT.PBP` and the `WADS/SOUNDFONTS/` folder in place.
3. Put your WADs in `PSP/GAME/DOOM/WADS/`, in any folders. The first start creates `WADS/`
   if it isn't there. No DOOM? [Freedoom](https://freedoom.github.io/) is a complete game
   that's free: put its `freedoom1.wad`, `freedoom2.wad` or `freedm.wad` there.
4. Start DOOM from the PSP's Game menu and choose a game in the launcher.

To update, extract the new zip the same way, over the old files: your WADs, settings and saves
stay.

```
PSP/GAME/DOOM/
├── EBOOT.PBP
├── doomargs.txt     (written by the first start)
└── WADS/
    ├── SOUNDFONTS/  (.sf2 SoundFonts and .op2 OPL banks)
    ├── freedoom1.wad
    ├── freedoom2.wad
    ├── steam/DOOM2.WAD
    └── mods/
        ├── scythe/scythe.wad
        └── Crispy n Brutal/      (a folder is one mod: its WADs and patches together)
```

The game keeps its settings, cache and icons in `PSP/PSPDOOM/`. Saves are in the XMB's Saved
Data.

## Level packs and mods

The launcher lists your games. What you add to them is chosen in a game's INFO (Cross), with L
and R:

- **MAPS:** a level pack, such as Scythe or Alien Vendetta, or DEFAULT for the game's own levels
  (packs not made by id are marked FAN).
  The pack's levels replace the game's of the same name; the others stay (DTWID on Ultimate
  DOOM: its three episodes, then the game's fourth).
- **MODS:** gameplay mods, such as Crispy n Brutal: new weapons, monsters or gore, no levels of
  their own. Turn on as many as you like.
- **PROGRESS:** each skill's finished levels, for what you play.

The launcher tells them apart by what is inside: a WAD with levels (MAP01 to MAP32, E1M1 to
E9M9) is a level pack, one without is a mod. A pack is offered on the games that have the
textures its levels use; a mod made for DOOM II on every game but the shareware one. The list
shows what is chosen after a game's title (`DOOM II: HELL ON EARTH + SCYTHE + MODS`).

**Getting them on the PSP itself:** OPTIONS > GET MODS fetches level packs and mods from the idgames
archive, Doom's mods since 1994, over Wi-Fi. BEST lists the best rated ones, each checked: every
level of theirs loads in this game. Square filters and sorts them. SEARCH looks through the whole archive by title and
author; what is marked NOT TESTED may not work, and mods made for GZDoom are refused. Cross shows all
there is of a mod: its details, what players said of it and its author's text (L and R). START fetches it, and once you have it, plays it on the game it was made for. You can go on looking
around meanwhile, and choose more: they are fetched one after another. START on one under way stops
it. MY MODS lists what you have, to play or delete. Many mods have a picture (their title screen),
shown beside the list, here and in a game's MAPS and MODS; they, the
reviews and the authors' texts are kept on the Memory Stick once seen (`PICTURES` and `READMES`,
beside the settings), for when there is no Wi-Fi. If something of a mod is lost, Square on its page
fetches it again.

**Adding your own without a cable:** OPTIONS > GET MODS > ADD MODS: START opens a page on the PSP,
over your Wi-Fi, and shows its address, such as `http://192.168.1.23`. Open it in the browser of a
phone or computer on the same network: your `WADS` folder, in the look of the game chosen in the
launcher. Drop level packs and mods there: WADs, ZIP files (unpacked for you) or whole folders. The
page says at once if one cannot run on the PSP (made for GZDoom). It also makes folders, and
renames, moves (drag), downloads and deletes what is there. Press Circle on the PSP when you are
done: the new ones are in MY MODS, and in the games' MAPS and MODS. The page has no password,
reaches only the `WADS` folder, leaves your games as they are, and is there only while its address
is on the screen.

A mod's author can say what it is in a `doompsp.txt` in its folder (each line optional):

```
title = My Mod
kind = mod                      (mod: a gameplay mod; maps: a level pack)
games = doom2, tnt, plutonia    (doom, doom2, tnt, plutonia, freedoom1, freedoom2, freedm)
```

The PSP has no command line, so DOOM's arguments go in `doomargs.txt`, beside the EBOOT. The
game writes it with every option a player may want, each showing its default: all are switched
off by a `#` but `-masterserver`, the internet's list of games (Chocolate Doom's, unless you
give another; a `#` before it: no internet games). Remove a `#` to use an option. The game
never writes over your file; delete it for a fresh one.

Every start checks the files the game provides and writes any that is missing, from its
defaults: `doomargs.txt`, and in `PSP/PSPDOOM/` the menus' settings (`default.cfg`, completed
with the settings a newer version adds), `bots.txt`, `quickchat.txt` and the icons in `icons/`.

**PSP-2000 and later:** if your custom firmware has an option for extra RAM for homebrew, turn
it on. Without it, some firmware gives the game only a PSP-1000's memory.

## Controls

| Button | In game | In menus |
|---|---|---|
| Analog stick | Move and turn | Navigate |
| D-pad | Move and turn | Navigate |
| Cross | Use, open doors | Confirm |
| Square | Fire | |
| Triangle | Next weapon | Back |
| Circle | Previous weapon | Back |
| L and R | Strafe | |
| Start | Menu | Close menu |
| Select | Automap; hold it online for quick chat | |
| Sound (♪), a short press | A screenshot | A screenshot |

On PSPs set to confirm with Circle (Japanese consoles), Circle confirms and Cross goes back.
SETTINGS → CONTROLS → KEY BINDINGS, in the launcher or in a game, changes every button but
Start, or picks the SHOOTER preset (R fires, L uses). Its WEAPON SELECT puts a weapon choice on a
button: tapped it does what it does, held L and R choose a weapon, switched to as it is let go.

In a game, OPTIONS opens the settings in tabs, as the launcher's: GAME (a level to start on and its
skill, the cheats, the crosshair), GRAPHICS, SOUND, CONTROLS and LAYOUT (the HUD, the minimap).

A short press of the sound button (♪) takes a screenshot, without stopping the game; held, it
mutes the sound as it always does. OPTIONS → GALLERY shows them (Cross: on the whole screen,
Square twice: deleted); they are PNG files in the PSP's Photo too, folder DOOM (`PICTURE/DOOM` on
the Memory Stick). The sound button needs custom firmware with a kernel bridge
(ARK-4, ARK-5 or PRO), as the Media Engine's sound does. With headphones, a press also changes the
sound mode, as the system does.

## Known issues

- **Big maps can be slow.** Classic maps run at 35 frames a second. Busy views in Legacy of
  Rust run at about 24 to 28. The biggest map there, MAP13, drops to a few frames a second in
  its huge open views, which are more than the PSP can draw at once.
- **A PSP-1000's memory** (or a later PSP without extra RAM) plays every map we tried except
  Legacy of Rust's MAP13. Big levels can stutter at first while their textures load, and the
  title screens play no demos.
- **Online play** has been tried on a real PSP over Wi-Fi, but not yet between two PSPs over
  ad-hoc.
- **Mods made for GZDoom or ZDoom** (ZScript, DECORATE, ACS) don't run.

## Reporting a problem

Open an issue on the [Issues page](../../issues) and say which game, which level and what
happened. If it crashes or slows down, turn on **LOGGING** in the launcher's SETTINGS → DEBUG,
play until it happens again, and attach `PSP/PSPDOOM/DEBUG/doom.log`.

## Support

DOOM for PSP is free and always will be. If you enjoy it:

<a href="https://buymeacoffee.com/retrokingarthur"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" height="41"></a>

## Licence

DOOM for PSP is free software under the GNU General Public License, version 2 or later (see
`LICENSE`). It is based on id Software's 1999 GPL release of the
[DOOM source](https://github.com/id-Software/DOOM).

- Online play speaks Chocolate Doom's network protocol, ported from Chocolate Doom 3.1.
- Bot skills follow ZDoom's "Cajun" bots.
- Sound uses [psp-media-engine-custom-core](https://github.com/mcidclan/psp-media-engine-custom-core)
  by mcidclan, under the MIT license (`third_party/psp-me-core/LICENSE.md`).
- The music's OPL chip is DOSBox's DBOPL (GPL 2 or later, from Chocolate Doom 2.2.1,
  `third_party/dbopl`); Doom's music driver on it is ported from Chocolate Doom's
  `i_oplmusic.c` by Simon Howard.
- DMXOPL3's instruments are [DMXOPL](https://github.com/sneakernets/DMXOPL) by sneakernets, under
  the MIT license (`third_party/dmxopl`).
- SoundFont music is [TinySoundFont](https://github.com/schellingb/TinySoundFont) by Bernhard
  Schelling, under the MIT license (`third_party/tinysoundfont`).
- The built-in SoundFont is HL1MGM by strixSF2 and Yingchunsoul (Stardream Studios), public
  domain, with samples from VCSL, FreePats, the University of Iowa and OSDK
  (`third_party/hl1mgm`).
- The screenshots and the website's artwork are from Freedoom 0.13.0 and FreeDM, © 2001–2024
  Contributors to the Freedoom project, under the BSD license (`docs/FREEDOOM-LICENSE.txt`).

This repository contains no game data. DOOM for PSP is not affiliated with id Software,
Bethesda or Sony. DOOM is a trademark of id Software; PSP and PlayStation are trademarks of
Sony Interactive Entertainment.
