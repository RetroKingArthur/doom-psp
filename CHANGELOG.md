# Changelog

Each section is a pull request; its lines are its commits.

## First start writes doomargs.txt and default.cfg

- doomargs.txt: # begins a comment, to the end of its line
- First start writes doomargs.txt: every option, switched off
- First start writes default.cfg: every setting at its default
- Docs: doomargs.txt and default.cfg are written by the first start

## Installation and validation: every start checks itself

- Installation: every start checks the game's files; the master server lives in doomargs.txt
- Installation: a module of its own (engine/install), apart from the game
- Installation: above the file system; every installed path and default its own
- Launcher: a module of its own (engine/launcher), apart from the game
- Launcher: outside the engine (src/launcher)
- Installation: outside the engine (src/install)
- Validation: every argument checked before it is used (src/validation)
- Validation: every setting checked once loaded
- Start-up: the launcher's (installation, arguments, settings, validation, screens)

## Launcher split into screens, model and interface

- Launcher: WadReader in a file of its own (launcher/wad_reader)
- Launcher: a game's look and the drawing in a file of their own (launcher/look)
- Launcher: the remembered choice, the key bindings and the list's rows in files of their own
- Launcher: the class's declaration in a header of its own (launcher/launcher_class.h)
- Launcher: a file a screen (launcher/screens), and the WAD scan
- Launcher: each screen's buttons its own handler; run() the loop only
- Launcher model: the saved servers (launcher/model/servers)
- Launcher model: the bots made (launcher/model/bots)
- Launcher model: the WADs' scan (launcher/model/wad_scan)
- Launcher model: what a launch is given (launcher/model/arguments)
- doomargs.txt: one owner, launcher/arguments
- Launcher: the installation and the validation under it (launcher/install, launcher/validation)

## Loading screen and loading wheel

- Launcher: a loading screen, saying what is happening
- Loading screen: in a Doom game's look, as the launcher is
- Loading screen: its own Doom-like look, a bar from 0 to 100
- A wheel turning while the game loads (sys/i_busy)
- Loading wheel: in the middle, embers in fire's colours, blending in

## Catalogue cache and faster CACHE ALL GAMES

- Catalogue: each WAD's scan kept (catalog.cache), read again only when changed
- CACHE ALL GAMES: the queue first, cache runs without sound

## Faster start-up and two-layer PSP file access

- Start-up: WADs told unchanged from the listing; long reads keep the screen moving
- PSP files: two layers, the reads over the official file API

## Cache writes in the background; ORDER.TXT once per load

- A level's geometry kept in the background
- Cache: ORDER.TXT updated once a load, not once a file read
- A rebuilt blockmap kept in the background

## Loading wheel everywhere, the melt, no wheel while caching

- Launcher: no LOADING notice over the list as a game starts
- Restarts show only the loading wheel; the loader draws at most every 33 ms
- The loading wheel everywhere, LOADING under it; no loading screen
- Launching a game melts the launcher away; the wheel turns on its own thread
- QUIT GAME melts the game away onto the loading wheel
- QUIT GAME melts onto black; the restart's timings in the log
- No loading wheel while caching

## Crosshair

- CROSSHAIR: off, or a cross in a colour of your choice

## Controls: STICK setting and STICK MOVES preset

- Controls: STICK (move + turn, move + strafe, off) and a STICK MOVES preset

## Release 1.1.2

- Release 1.1.2: VERSION, and the site's changelog

## Respawn melts the death screen onto the loading wheel

- Respawning melts the death's screen away onto the loading wheel

## Release 1.1.3

- Release 1.1.3: VERSION, and the site's changelog

## Sound comes back after the PSP sleeps

- Sound after sleep: the Media Engine held in reset while the PSP sleeps, its code copied back and restarted on waking

## Levels load fast with big mods

- Levels load fast with big mods: the zone keeps its free total, not walked for every image

## FRAME RATE 60: frames drawn between tics

- Frames between tics: what moves drawn part way (video_interpolate)
- FRAME RATE: 35 FPS or 60 FPS, in CONTROLS & DISPLAY and SETTINGS
- PSP: FRAME RATE 60 paced by the display, a missed refresh not waited out

## Crispy n Brutal plays: far DEHACKED numbers, blood colours, WAV sounds

- Crispy and Brutal plays: DSDHacked numbers kept compact, missing sprite frames, Dropped item
- WAV sounds play: PCM, 8- or 16-bit, mono or stereo, converted for the mixer
- Blood color: blood in its bleeder's colour (DSDA-Doom's DEHACKED field); one function says how a thing is coloured

## Release 1.2.0

- Release 1.2.0: VERSION, the site's changelog and features, README

## One renderer interface

- One renderer interface: the game draws its view through ViewRenderer, software or hardware

## The hardware renderer in files of its own

- The hardware renderer split up: render/hw (see-through colour, images, geometry and its cache, skies, the scene)

## GRAPHIC DETAIL: LOW draws the weapon and the floors right

- Low detail: the weapon and things drawn whole, floors no longer run over what is beside them; the invisible weapon and players' colours too

## The launcher and its games in one program

- QUIT GAME goes back to the launcher without the PSP starting the program again: the game is unloaded (PER_GAME), the next one loaded
- The next game's memory: sized from two free pieces, cleared before each game
- The old way is gone: the program never starts again by itself, after a network game neither, nor when little memory is left
- The program, its launcher and the game apart: program/ runs them in turn; the engine plays one game and knows no launcher; the launcher leaves nothing in memory while a game plays

## DEHACKED by mod standard

- DEHACKED by mod standard: each names the fields, flags and actions it adds in a table of its own
- DEHACKED: the reading of values and lines shared between the sections

## The mods' rules in one place

- By whose rules a game is played (Boom's, MBF's, MBF21's): decided and asked for in one place (play/p_rules)
- MBF's monsters in files of their own: whom to fight (play/p_targets), where to step (play/p_footing); the original's stay in play/p_enemy

## Release 1.3.0

- Release 1.3.0: VERSION, the site's changelog

## Level packs and gameplay mods on any game: INFO's MAPS and MODS pages

- INFO's pages are GAME, PROGRESS (LEVELS FINISHED before), MAPS and MODS
- Level packs (Scythe, Alien Vendetta) are no longer games of their own: MAPS chooses one for DOOM's or DOOM II's game (any version, Freedoom too); without such a game installed, a pack is listed greyed under LEVEL PACKS, saying which it needs
- Gameplay mods (Crispy n Brutal: weapons, monsters, gore, no levels of their own) neither: MODS turns them on for any game but the shareware one (DOOM II's on DOOM's games too, their DOOM II monsters not being in those levels)
- A game with a pack or mods keeps its own saves, cache and progress; one alone on the game it ran on before keeps what it made there, and an old choice of it (CURRENTLY PLAYING, the last played) moves to that game
- The list shows a game's pack and mods after its title (+ SCYTHE + MODS)
- Online: a host's game with a pack or mods is joined with them, if you have them, whatever is chosen here
- Mods without maps (sounds, weapons) are found too

## PROGRESS: every level a level pack plays

- PROGRESS with a level pack lists its levels and the game's it does not replace (DTWID on Ultimate DOOM: its 27 and episode 4, all played); with UMAPINFO, its own only

## Level packs and mods on the right games: textures, doompsp.txt

- A level pack goes on the games of its kind (DOOM's, DOOM II's or Final DOOM's) that have the textures and flats its maps use: one made for Plutonia on Plutonia, a DOOM II one on DOOM II, Freedoom and Plutonia (which has DOOM II's textures); read once a WAD, kept in catalog.cache
- A mod's folder may say what it is in doompsp.txt: title, kind (mod or maps) and games (doom, doom2, tnt, plutonia, freedoom1, freedoom2, freedm)

## Release 1.4.0

- Release 1.4.0: VERSION, the site's changelog, mods and pictures, README

## Sleep during loading

- Put to sleep while a loading screen shows (a level, the launcher starting after QUIT GAME), the PSP did not wake: it hung, the screen in stripes. It now waits until loading is over (a second or two), then sleeps

## Sleep and the Media Engine: parked before, tried again after

- Now and then, after a sleep, the Media Engine did not answer its restart and the game stayed silent; it is now reset and tried again, up to five times, a tenth of a second apart (a restart takes 2 ms: it was never a matter of waiting longer)
- Before a sleep the Media Engine is parked between two blocks of sound, touching no memory: switched off by the sleep in the middle of mixing, the PSP could fail to wake (about one sleep in ten with sound; none in 16 without)

## Release 1.4.1

- Release 1.4.1: VERSION, the site's changelog

## Sleep: the Media Engine's caches cleared at its start

- After a sleep the Media Engine's caches hold anything (they lose their power), and it started with them as they were: it ran what was no code, did not answer, and wrote what was no data over the memory; on some PSPs the game froze at every wake. They are now cleared first, as the system's own Media Engine start does

## Release 1.4.2

- Release 1.4.2: VERSION, the site's changelog

## Mod support: get mods on the PSP over Wi-Fi, or add your own

- OPTIONS: GET MODS: level packs and mods from the idgames archive, fetched by the PSP over Wi-Fi: the best rated (195, every level of each loaded by this game first), or the whole archive searched by title and author; one press fetches, unpacks and adds a mod, the next plays it. MY MODS: those you have, to play or delete
- Mods are fetched while you look around, one after another: how far each is stands in the list; START on it stops it
- The lists show the chosen mod's picture (its title screen), with its details under it: GET MODS, and a game's MAPS and MODS. One not here yet has it where it is near its ZIP's beginning (84 of the best rated: only that part is fetched); those seen are kept on the Memory Stick
- Cross on a mod shows all there is of it: INFO, the archive's REVIEWS (stars, who, what they said), its author's README
- BEST has a FILTER (Square): the game, how many maps, the years, those not here yet; and the order: best rated, newest, most voted, smallest. It is remembered
- What was seen is kept and shown without Wi-Fi: pictures, reviews, readmes (these looked at again, quietly, once there is Wi-Fi). Square on the page of a mod you have: GET AGAIN; one whose WADs are gone can be fetched again
- GET MODS connects to Wi-Fi while you look around
- The launcher's own keyboard, over the screen's lower half, in place of the system's, in the colour of the launcher's font; GET MODS shows what matches as you type
- Level packs on the games they are for: Freedoom, with DOOM II's textures in both its phases, no longer takes a pack from DOOM or DOOM II; textures in a WAD of their own are seen (Back to Saturn X is on DOOM II)
- Mods that come or go while the launcher runs are in the games' MAPS and MODS at once
- Secure connections (TLS 1.2, mbedTLS): the server must prove who it is, also to a PSP that has forgotten the date
- ADD MODS, GET MODS' last tab: START opens a page on the PSP, and a browser on the same Wi-Fi sends it level packs and mods, no cable: WADs, ZIPs (unpacked by the browser) or folders, each checked first (made for GZDoom: said at once). Only the WADS folder, never the games themselves, and only while the screen is open
- Its page is a file manager for the WADS folder (folders, rename, move, download, delete): a dark background, folders and files with icons of their own, the face shows how much room the Memory Stick has; its letters and colours are the launcher's font's (SETTINGS: FONT)
- The launcher looks at its files again after it, without a restart, and says what is new

## Screenshots with the sound button, and a GALLERY to see them

- A short press of the sound button (♪) takes a screenshot, in a game or in the launcher; held, the sound mutes as always. The game does not stop for it: the GE copies the display as a frame is shown, a thread below the game's saves it as a PNG in the PSP's Photo (PICTURE/DOOM)
- HELP: SCREENSHOTS says so, and whether this PSP has the button for it
- OPTIONS: GALLERY: the screenshots on a grid, the newest first; Cross shows one on the whole screen in its own colours, left and right the next, Square twice deletes it
- What says a screenshot was saved is not in the next one, and one pressed for while the last is saved is taken after it

## Release 1.5.0

- Release 1.5.0: VERSION, the site's changelog and mods, README

## Sound: music on a SoundFont, OPL as on DOS, reverb; big maps in hardware

- SETTINGS in tabs (L and R): GRAPHICS, SOUND, LAUNCHER, DEBUG
- SOUND: MUSIC plays on a SoundFont (HL1MGM by strixSF2 and Yingchunsoul, built in: General MIDI on recorded instruments), on OPL2 (the Sound Blaster's chip, driven as DOOM drove it) or on DMXOPL3 (the OPL3 with DMXOPL3's instruments). It changes as you choose
- Your own SoundFonts (.sf2) and OPL banks (.op2) in WADS/SOUNDFONTS, by cable or over Wi-Fi with ADD MODS, join them there
- SOUND: REVERB, on the music or on all sound: how much, how big a room, how bright
- Sound effects: no more clipping in loud fights (a limiter), less hiss (a low-pass by each sound's own rate), each at its own pitch
- Music goes on through controllers, songs switched mid-way and level changes; the OPL is as loud as a SoundFont
- Audio without a lock between the game and the Media Engine, two blocks rendered ahead
- Big maps stay in the hardware renderer: a level's geometry may be in the zone's spare room (Legacy of Rust's MAP13 with Crispy n Brutal was drawn in software, for want of memory)
- What is prepared for a level is kept with many mods loaded too (small files no longer hold one of the PSP's few file handles)
- Running out of memory is said on the screen and in DOOM.LOG, with where, rather than ending at the XMB; a PSP-2000 or later keeps more memory for what is outside the zone
- The release is a ZIP to extract on the Memory Stick

## Release 1.6.0

- Release 1.6.0: VERSION, the site's changelog; the release workflow makes the ZIP

## SoundFont music: smoother notes, none cut off

- SoundFont music: between two samples, a curve through four rather than a line through two: high notes are cleaner
- More notes than the PSP plays at once (32): the one least heard fades out for a new one, rather than a note cut off while it could be heard
- A note faded too far to be heard is no longer rendered; the mixing in whole numbers: no slower than before
- The oldest of two notes as loud makes room, and one still starting counts as loud as it gets

## Release 1.6.1

- Release 1.6.1: VERSION, the site's changelog

## In-game settings: OPTIONS in tabs like the launcher's, HUD layouts, minimap, weapon select

- The tab row and the letters' colours shared by every screen (render/v_buttons)
- The settings page, from the main menu's READ THIS!, in place of the help pages
- The settings page and the game list: no headings, their tabs at the top
- More room round the tabs at the top, on the settings page and the game list
- One margin for every screen's edges, and the line under the game list's tabs
- Tabs: a component of their own (render/v_tabs), for every screen
- Tabs: the line under them is a screen's choice; the game list has none
- Music: the OPL's instruments changed mid-song keep each channel's program
- The sound settings' rows in one place (game/m_sound_rows), for launcher and game
- The settings page: SOUND, as in the launcher
- The settings page: HIDE (Triangle), and the launcher's bottom bar as a component
- DOOM.LOG: the Media Engine's average block time no longer wraps
- GRAPHICS on the settings page, the same rows as the launcher's, with RENDERER
- SHOW FPS in GRAPHICS; the graphics settings out of the game's old menu
- Settings page: CONTROLS; the old CONTROLS and Sound Volume menus removed
- Settings page: LAYOUT and GAME; it is OPTIONS, the old menu and READ THIS! gone
- HUD: STATUS BAR or FULL SCREEN, in place of SCREEN SIZE; a better full-screen display
- HUD: SIZE, 75% to 150%, for FULL SCREEN
- HUD: ONE LINE, with the status bar's face; FULL SCREEN is now CORNERS
- HUD: ONE LINE's face at the bottom in the middle
- HUD: ONE LINE: the medikit by the health, the weapons over the ammo, the keys beside
- HUD: the ammo's icon a space from its count, the keys right beside it
- HUD: FACE, on or off, for CORNERS and ONE LINE
- Settings page: the buttons and their presets in CONTROLS
- One list of settings, made and drawn in one place, for the launcher and the game
- The launcher's SETTINGS has the game's tabs; KEY BINDINGS opens from CONTROLS
- Launcher: KEY BINDINGS no longer in OPTIONS
- MINIMAP: the automap in a corner of the view, its size and shape
- The settings' rows and their list in ui/, not game/ and render/
- WEAPON SELECT (HOLD): choose a weapon with L and R, changed to on release; the minimap zoomed out
- GAME first, with LEVEL, SKILL and the cheats; out of the launcher's INFO
- The Master Levels: maps for DOOM II, on its MAPS page, not games
- CROSSHAIR: a SHAPE to choose
- GAME's LEVEL and CHEATS open a popup; the minimap's ZOOM
- Settings page: what was changed saved as it closes
- WEAPON SELECT on a button, besides what it does; the minimap further out
- Docs: the settings in the game, the HUD, minimap, crosshair, weapon select, the Master Levels

## Release 1.7.0

- Release 1.7.0: VERSION, the site's changelog

## Official add-ons on their game's MAPS page

- Official add-ons of levels: maps for their game, not games (No Rest for the Living, Legacy of Rust, SIGIL, SIGIL II)
- Docs: the official add-ons on their game's MAPS page
- CROSSHAIR and its SHAPE: in GAME, not GRAPHICS
- The id Deathmatch Pack on DOOM II's MAPS page, as the other add-ons

## MY GAMES: your own games

- Launcher: OPTIONS: MY GAMES: your own games (a game, its pack and mods, a name, a tab)
- MY GAMES: the game, then its EDITION (only for a game with several)

## The BFG Edition, and the editions' names

- The BFG Edition: its games listed, DOOM II's title, MAP33 (Betray)
- Editions named CLASSIC, BFG and ID24, everywhere
- DOOM with its fourth episode listed as DOOM

## One list to pick from, everywhere

- One list to pick from, everywhere: MAPS, MODS, MY GAMES' choices

## MY GAMES: a background for each game

- MY GAMES: BACKGROUND, the picture behind a game of the player's own

## MAPS: DEFAULT, and FAN beside fan-made packs

- MAPS: DEFAULT for the game's own maps; FAN beside packs not official

## GET MODS: filter by type

- GET MODS: FILTER's TYPE (level packs or gameplay mods), on every tab

## Graphics: GAMMA for a darker screen

- GRAPHICS: GAMMA, Doom's gamma correction (OFF, 1 to 4)
- Settings applied by who applies them: M_ListenSettings, M_SettingsChanged

## Release notes from the pull requests; the version on the game list

- A release's notes list its pull requests; the version on the game list

## Release 1.8.0

- Release 1.8.0: VERSION, the site's changelog

## INFO: LEVEL and SKILL on GAME again

- INFO: LEVEL and SKILL on GAME again, where PLAY starts the game

## Graphics: the 3D scene's textures kept in VRAM

- Graphics: the 3D scene's textures kept in VRAM

## Faster Legacy of Rust: sight checks, minimap, the 3D walk, DRAW DISTANCE

- Minimap: only the lines near its window, by the blockmap
- Sight checks: each line's ends packed, no validcount mark
- Fire skies: the spread with its sizes and random place in locals
- Sight checks: the trace's side test with its factors read once
- Sight checks: the nodes' partitions and children packed
- -record: the demo written when the player quits or leaves the game
- 3D: the clip works out each vertex's plane distance once
- 3D: a clipped edge's colour as it is when both ends are lit alike
- 3D: polygons drawn alike sent as one indexed triangle list
- 3D: a floor's or ceiling's light worked out once, not at every corner
- HW TEST: COARSE FLOORS, the light grid at 512 units
- 3D: no geometry lost when the vertex arena fills: it starts again
- HW TEST SAMPLE: where the time goes, sampled
- Minimap: a line's flags first, its ends from the packed copy
- HW TEST SAMPLE: interp and input parts of the tic
- Monsters: the cheap tests before the sight check, where they settle it
- Sight checks: a seg knows its line's number
- Sight checks: the segs' line numbers in an array of their own
- Things: what a thing at rest reads each tic, next to each other in mobj_t
- HW TEST SAMPLE: walls, floors, rooms and the tree in finer parts
- FRAME RATE 60: one pass over the thinkers a tic; the stored position by the position
- Minimap: the lines near it marked a bit each, read in order: no sort
- 3D: a seen line's automap flag written only when not set; SAMPLE: walls, floors, rooms finer
- 3D: the walk reads packed nodes; box tests with fewer products and compares
- 3D: WIDE's edges drawn: the culling margin follows the view's width
- 3D: a vertex's angle and its frame side by side; SAMPLE: a seg's prep finer
- sector_t: what the view reads first, in one 64-byte block
- 3D: a seg's sectors as seen worked out once, the front from its subsector
- PSP 3D: the vertex arena's new cache lines claimed, not read
- HW TEST COUNTERS: the CPU's own counters, per frame, at each perf report
- GRAPHICS: DRAW DISTANCE, how far the hardware view goes (default FULL)
- GRAPHICS: DRAW DISTANCE AUTO, nearer only while the frame rate is low
- DRAW DISTANCE AUTO: the step by how far under AUTO BELOW the frame rate is

## The updater: UPDATE in OPTIONS, AUTO CHECK, RESTART NOW, OTHER VERSIONS

- UPDATE: the latest release asked for, against the version running
- UPDATE: OPTIONS' page, AUTO CHECK, and a newer version said by the version
- Secure connections: GitHub's authorities (UPDATE's API and downloads)
- UPDATE: the newer release downloaded, checked against GitHub's SHA-256
- UPDATE: the release put in place, the one before kept, RESTART NOW asked
- UPDATE: the kept one's title in a PARAM.SFO made again, its field full size
- UPDATE: the ZIP closed before it is deleted after an install
- UPDATE: OTHER VERSIONS, any release for the PSP downloaded, an older one too
- UPDATE: OTHER VERSIONS offers only those with the updater (1.9.0 on)

## Release 1.9.0

- Release 1.9.0: VERSION, the site's changelog

## Faster play and loading: sight, MIPS hot loops, the fire sky, Memory Stick reads

- REJECT: an empty lump leaves no table, not one of zeros
- Sight checks: a line wholly on one side of a partition goes down it, no call
- Sight checks: the wall that blocked a ray remembered, tested first next time
- 3D: floors' and ceilings' corners worked out in MIPS on the PSP
- 3D: each polygon's plane test and copy in MIPS on the PSP
- Nodes keep their boxes in whole map units: 40 bytes a node, not 56
- Fire skies: the spread with no multiply or wrap test inside, colours by a table
- 3D: walls' texture coordinates times one over the texture's size
- Monsters' sides kept until the things change, not made again each tic
- R_PointInSubsector walks the packed nodes, 24 bytes a node, not 40
- Software renderer: sprites sorted in n log n steps, the same order
- Loading: the map's parts timed in the log; nodes and sides read faster
- Loading: a rebuilt blockmap's lines tested in whole numbers
- Loading: each map step's reading time in brackets in the log
- PSP: large reads in 256 KiB pieces, not one read in the background
- PSP: every read through the file's block, from a sector's start

## LAYOUT: HUD NONE, only the weapon; MESSAGES

- LAYOUT: HUD NONE, only the weapon over the view
- LAYOUT: MESSAGES, as on GAME (what you pick up, shown)

## GET FREEDOOM: no games, Freedoom offered and installed

- GET FREEDOOM: no games found, Freedoom offered, fetched, checked and installed

## Fix: textures after a level restarts

- PSP: a level restarted after a death draws its textures again, not the melt's frame

## HARDCORE: one save, gone if you die

- HARDCORE: one save, the game's own, gone if you die

## Launcher: SELECT updates; PLAY MARKED gone

- Launcher: SELECT updates (a newer version known), PLAY MARKED gone

## LAYOUT: SIZE, Doom's smaller views back

- LAYOUT: SIZE, Doom's smaller views in their border, back

## Release 1.10.0

- Release 1.10.0: VERSION, the site's changelog

## HARDCORE from the launcher: INFO starts a run

- HARDCORE: chosen on the launcher's INFO, under LEVEL and SKILL (-hardcore)

## WIDE: the software view twice as fast on the PSP

- WIDE: the software view drawn in rows the data cache keeps (448), copied into the frame
- WIDE: the whole frame in rows of 448 (SCREENPITCH), the view drawn in place: no copies

## Software view faster: walls, floors, the minimap, the frame shown

- Software view: wall columns' texture, light and scale only where they draw
- Software drawers: their tables and steps read once, not each pixel
- Software drawers: walls four pixels a step, floors four pixels a store
- PSP: a frame with no 3D scene under it copied into VRAM, then drawn from there
- Minimap: its circle's rows worked out once a size; a line's colour once

## LOGGING: the machine, the frames, the settings

- LOGGING: the machine, each window's hitches and memory, the settings changed
- LOGGING: nothing private (no Wi-Fi names, player names or addresses)
- LOGGING: the diagnostics in one module (game/d_diag)
- LOGGING: the custom firmware, the board's chips, the program's size, where it runs, the system's settings

## Release 1.10.1

- Release 1.10.1: VERSION, the site's changelog

## Software view: angles kept, frames shown while the game goes on

- Software view: the angles to the vertexes kept for the view being drawn
- PSP: a frame drawn from its VRAM copy shown by a flip thread, the game going on
## Memory: big maps on a PSP-1000's 32 MB

- No string streams: the autotest script and the catalog's text files split by hand
- PSP: the save's 705 KB buffer taken for each operation on a PSP-1000's 32 MB
- Nodes kept once: a node is its partition and children (24 bytes), its boxes apart
- Sides: what else their texture names are kept apart, for the sides that have any
- Sounds preloaded only where there is memory: on a PSP-1000's 32 MB, each read when first played
- Out of memory in a game: the player told, the game left for the launcher (no crash)
- Lines: their slope type and translucency in the two bytes after the tag (76 -> 68 bytes)
- Sight: the packed lines kept only where the zone has room (2 MB to spare after)
- Textures of one patch over their whole width: no column lookups, the patch's own offsets read
## WEAPON SELECT: its buttons chosen

- KEY BINDINGS: WEAPON SELECT's PREVIOUS and NEXT, the buttons that choose while it is held (L and R as before)
- WEAPON SELECT's choice shows the buttons that choose

## Support

- README: a Support section (Buy Me a Coffee); the repository's Sponsor button (.github/FUNDING.yml)

## Legacy of Rust from the launcher on 32 MB

- SoundFont let go of while a game's zone is made, read again after (where memory allows)
- A cached lump's tag only ever raised: the ID24 status bar's graphics never purged under it (a crash at a door on 32 MB)
- Zone: the headroom counts the free memory in all its pieces (after the launcher: 1 MB more zone on 32 MB)

## Sight: answers kept while nothing moves

- Sight: an answer kept for its ray and heights while no floor or ceiling moves

## Release 1.11.0

- Release 1.11.0: VERSION, the site's changelog

## SCREEN NATIVE: the PSP's own 480x272 pixels

- NATIVE groundwork: the frame's height a variable (ORIGHEIGHT, NATIVEHEIGHT), screens grown when first needed, SCREEN NATIVE (a game's frame 480x272, the launcher's WIDE), the classic 2D centred down the frame too (TALLSCREENDELTA)
- NATIVE: the view at Doom's shape on square pixels (yprojection: rows 1.2 times the columns'; WIDE's view, at the display's pixels); visplane rows of 16 bits, as wide as the frame
- NATIVE: the status bar at the frame's bottom, messages and the FPS at its top, the automap's title over the bar (V_RowsAt); the title, intermission and finale shown as the classic screen, the display's height at 4:3 (Video::showPart); the hardware view at Doom's shape; the full-view checks by the frame's height
- NATIVE: the settings page's hints at the frame's bottom, its rows down to them (V_HintNoteY, V_HintLineY: the classic rows in a 200-high frame)
- NATIVE: its screens grown before the zone, not after
- NATIVE: a WAD's full-screen HUD (SBARDEF) at the frame's bottom
- The span check told as checked, with the frame's and view's sizes; -nohwgeometry
- The view made for the frame's size before it is drawn, a SCREEN chosen meanwhile
- The HUD in one place (ui/hud_layout): which is shown, and where; THE WAD'S a choice
- The UI's classic-screen placement in one place: buttons, outlines, finale, messages
- SCREEN turned quickly: the frame's size no longer changes under the view drawn
- NATIVE: pages drawn tall, Doom's pictures at their own shape

## HARDCORE from the title screen

- INFO's HARDCORE with TITLE SCREEN too: the run NEW GAME begins

## Big maps on 32 MB: smaller geometry, music, loading

- The hardware renderer's geometry a quarter smaller, the picture the same
- A 32 MB PSP: a level's music no longer crashes the game when memory is short
- Loading a big map: its segs' lengths without 64-bit conversions

## GRAPHICS: DRAW DISTANCE and AUTO for both renderers

- DRAW DISTANCE for whichever renderer draws; what draws decided in one place
- GRAPHICS: one AUTO for whichever renderer draws: DETAIL, nearer, SMALLER

## Release 1.12.0

- Release 1.12.0: VERSION, the site's changelog

## PROGRESS: NORMAL RUNS and HARDCORE RUNS on Triangle

- PROGRESS: Triangle shows HARDCORE's own, the levels finished in a run
- PROGRESS: NORMAL RUNS, not ALL GAMES, the other of HARDCORE RUNS

## OPTIONS: AUTO SAVE, each game's own

- OPTIONS: GAME: AUTO SAVE, each game's own, off unless chosen

## Demos: RECORD DEMO in a game, played back from the launcher

- Demos: RECORD DEMO in a game, the game's DEMOS played back from the launcher
- Demos: a file's number read without atoi; the list's room made first

## Hardware: watertight floors and ceilings, a dark minimap as a level melts in

- Floors and ceilings: no line of light dots along a polygon's edge (hardware)
- Minimap: dark, not white, while a level melts in (hardware)
- Floors and ceilings: a neighbour's corner near an edge put on it (no cracks)
- Floors and ceilings watertight: pieces cut by walls onto nothing only; near twins joined
- Floors and ceilings: near twins' edges indexed without a narrowing cast
- Floors and ceilings: a negative row's cell key made without undefined behaviour

## Memory: the zone grows and saves memory before the launcher, 32 MB caches again

- Zone: a run behind the rover found before memory runs out
- Zone: what is kept past a level taken from its end; its use logged before each level
- Memory: the C++ heap counted by owner, told as each level loads
- Zone grows into the heap's spare memory before the game gives up
- Memory savers before the launcher: the SoundFont, then the hw geometry
- 32 MB: the 3D scene's buffers come from the zone only while hardware draws
- Zone: the rover moves past every block its look finds (flats thrashed)
- Build: a test copy with the code not run in play made small (-Os)
- Build: the code not run in play is small (-Os) by default
- Zone: a region's fences owned by a mark of their own (no void** to void*)
- Software planes and wall clips in the zone: no heap crash in a wide view
- Software planes' rows in chunks of 32 planes, made as a view reaches them

## README: Buy Me a Coffee beside the title

- README: the Buy Me a Coffee button beside the title, the Support section gone

## Memory: walls' clips in zone chunks, plane rows cleared

- Walls' clips (openings) in zone chunks, none moved; growth logged
- Software planes' row chunks cleared as they are made (a zone block's old bytes)
- Software planes' chunk lists released whole as a game ends

## NATIVE hardware sky as the software's (#90); screenshots saved in seconds

- NATIVE, hardware: the sky no longer wraps its mountains over its top (#90)
- Hardware: sky ceilings as high as the software renderer's (a building's top no longer cut, #90)
- Hardware: a sky area's bounds up to the sky's top
- Hardware: the sky's columns as the software's, each screen column's angle (#90)
- Screenshots saved in seconds, not half a minute (the Memory Stick light on and on)

## Release 1.13.0: VERSION, the site's changelog

- Release 1.13.0: VERSION, the site's changelog

## UI art in a sprite sheet; MESSAGES and CROSSHAIR in LAYOUT

- UI art in a sprite sheet: art/ui.png built in; the buttons drawn from it
- UI art: the crosshairs, the loading letters, the star and the pencil from the sheet
- UI art: sprites named as constants (art::sprites::buttons::cross), no lookups
- Assets: our own files in one place (core/a_assets), the player's own first
- Settings: MESSAGES and CROSSHAIR in LAYOUT only (MESSAGES was shown twice)
- Art and sound: reasons and the built-in SoundFont's name as string views

## Release 1.13.1: VERSION, the site's changelog

- Release 1.13.1: VERSION, the site's changelog

## Bots: aim without moving the view (bot matches no longer drawn doubled)

- Bots: aim without moving the view (a bot match no longer draws doubled)

## CONTROLS: DEAD ZONE for the analog stick

- CONTROLS: DEAD ZONE, how far the stick moves before it counts (0-50%, 22% as before)
- Input: the dead zone logged as it is applied

## DETAILS: BOTS, an offline game with bots

- DETAILS: ✕ BOTS, an offline game with bots; HOST's CONNECTION AD-HOC or WI-FI
- Site: the BOTS screen in the bots' screenshot

## Release 1.14.0: VERSION, the site's changelog

- Release 1.14.0: VERSION, the site's changelog

## Network: PREDICTION, your own moves shown at once

- Network: PREDICTION, your own moves shown at once, not a ping late
- Prediction: the move code's globals kept in a typed struct (no byte copies)
- Prediction: the kept globals' members named kept_* (GCC: a member may not change a name's meaning)

## PS Vita: a native build (DOOM.vpk), playable with no sound yet

- PS Vita: a native build (DOOM.vpk), playable with no sound yet

## Vita: our own GXM context in place of libvita2d, frames never waited for

- Vita: our own GXM context in place of libvita2d, frames never waited for

## Vita: NATIVE's software view at the screen's 960x544

- Renderer: the view's own buffer and its window in the frame apart (VIEWSCALE)
- Vita: NATIVE's software view at the screen's 960x544, in a layer under the frame

## Vita: the hardware 3D view on the GPU (GXM), at the screen's 960x544

- Vita: the hardware 3D view on the GPU (GXM), at the screen's 960x544

## Hardware view: hidden walls by exact spans, not whole columns (no slivers of sky)

- Renderer: the view buffer and its layer a game's (PER_GAME)
- Hardware view: hidden walls by exact spans, not whole columns (no slivers of sky)

## Hardware view: light by distance on the GPU (Vita), floors no longer cut into bands

- Renderer3D: lightsByDistance / setLight, a draw's light level worked out per pixel by its depth
- Hardware view: with the GPU's light, white vertices and no floor grid (far fewer polygons)
- Hardware view: a floor of many corners stored as fans (no corner limit overrun)
- Vita: the light in the shader (the software view's light by distance, per pixel); the main thread's stack 4 MiB

## Hardware view: things as high as in software, not lifted onto the floor

- Hardware view: things as high as in software; a picture's part below the floor laid on the floor, not lifted

## Hardware view: a sky drawn only where its surfaces show (none indoors)

- Hardware view: the main sky marked as the others are, drawn after the scene where it shows; a view with no sky draws none

## Vita: Boom's coloured fog again under the GPU's light

- Vita: the fog pass darkened by the GPU's light (white vertices had left it no fog)

## Vita: no suspend while the game runs with no button pressed

- Vita: the system told the game runs (a demo, an intermission, a timedemo did not keep it awake)

## Vita: HW TEST SAMPLE, and the renderer's own parts in it

- Vita: HW TEST SAMPLE's sampler (a thread on a core of its own, the phase counted some 5,000 times a second)
- Vita: the renderer's parts marked (test, emit, send), as the PSP's

## Vita: less of the renderer's time per polygon and per draw

- Vita: the last polygon's texture copy and palette used again without a search
- Vita: a window's draws sorted by keys made once; 1024 draws a window (bigger batches)
- Vita: the depth, stencil and texture state set only when it changes

## Vita: the light in the vertices, not a batch's

- Vita: each polygon's light carried in its vertices (polygons in different light drawn in one batch, no light uniform per draw)

## Vita: the 3D view's batches drawn by a thread on core 1

- Vita: a full window of draws handed to a thread on core 1 (sorted, indexed, sent to the GPU) while the next is filled
- Vita: translucent draws kept in their order within a window (no window of their own each)

## Vita: the LOADING wheel on a thread of its own (no stalls while a level loads)

- Vita: the loading wheel turned by a thread on the third core, 30 frames a second whatever the load is doing (it froze during long steps, the hardware view's geometry); a message box stops it meanwhile

## Hardware view: the scene built on another core while the walk goes on (Vita)

- Platform: System::startOnCore / finishOnCore, a job on another core the caller waits on (none: done in place)
- Hardware view: where there is one, the walk only decides what is seen (and hides), the subsectors drawn there in its order
- Vita: startOnCore's thread on the third core; the sampler's phase and the heap's counts by owner kept atomic

## Launcher: the device's own screen, whatever SCREEN is

- Platform: Video::displaySize, every backend's display (the PSP's 480x272, the Vita's 960x544)
- Launcher: its frame the display's size at the largest whole-number scale (the Vita's 2x: sharp, not stretched); SCREEN only a game's
- Launcher: the title picture in the middle of a taller frame

## Launcher: its own SCREEN and SMOOTHING, apart from the game's

- Launcher: SETTINGS: LAUNCHER: SCREEN (NATIVE, the display's own size at a whole-number scale; 4:3, WIDE, FULL) and SMOOTHING (off by default), changed apart from GRAPHICS' (the game's)

## Launcher: always the display's own screen; SETTINGS rows by enum

- Launcher: no SCREEN of its own: always the display's own screen (SETTINGS: LAUNCHER keeps SMOOTHING)
- Launcher: SETTINGS: LAUNCHER's and DEBUG's rows by enum (LauncherRow, DebugRow), each described and changed by a switch, not by its index

## Launcher: the display's own pixels, a pixel each (the Vita's 960x544)

- Launcher: its frame the display's exact size, bounded by nothing of the game's (MAXSCREEN is the game's renderer's): the Vita's 960x544 at 1x, the PSP's 480x272 as before; its art at its own size for now
- Screen: no PSP size in the engine: NATIVE is the display's own (Video::displaySize), the most a frame can be the platform's build's (the PSP's 480x272, the Vita's 960x544)

## Renderer: its lookup tables as big as the platform's view

- Renderer: the view's row and column tables sized by the platform's biggest view (MAXVIEWWIDTH/HEIGHT), not Doom's 1120x832 (a view past it, a display bigger than the biggest frame drawn in a layer, wrote past them)

## UI: drawn in units at a whole-number scale, on any screen

- UI: render/v_ui: the launcher's screens and the shared helpers (buttons, tabs, footer, setting rows, popups) laid out in units, each a square of the frame's pixels: the scale the most whole times 480x272 units fits the screen (PSP 1x, Vita 2x, 1920x1080 3x), what is left over more room; the game's own graphics untouched

## Launcher: lists down to the bottom lines, on any screen

- Launcher: a screen's rows reach the bottom lines (footerTop: the UI's room), not row 172 of a 200-high screen: more rows on the PSP's 272 (GET MODS 20 not 13), more again on a bigger screen
- Launcher: no title at the top of a screen; the tabs at the top with a line under them as the game's settings page has, and room under it; a game's or a mod's name under the line on its pages
- Launcher: a frame on every screen: a dark red band at the top and the bottom, red lines on the title picture's edges, the tabs in the middle of the top band (the current one on Doom's red), the bottom lines in the bottom band; L and R without their shadow
- Launcher: the frame neutral: charcoal bands, a grey bevelled edge on the picture's top and bottom (the game's letters and picture keep the colour; the current tab still on red)
- Launcher: the game's picture as wide as the screen between the frame's edges, in its own shape (its top and bottom cut), scaled at the screen's own pixels and smoothed into the palette
- Launcher: no bands or edges: the game's picture behind the whole screen, the tabs and the bottom lines over it (a game with a widescreen version: that version's picture, its classic one too); scaled by picking pixels (quick: each game's once, kept), no smoothing
- Launcher: the tabs and the bottom lines each in the middle of their part of the screen, as much room over them as under

## Launcher: MODS on the game list's SELECT, opened at once

- Launcher: MODS (what was OPTIONS' GET MODS) on the game list's SELECT, back to the list; its hint SELECT MODS beside START PLAY, the version kept above them; SELECT no longer UPDATE's question (OPTIONS: UPDATE)
- Launcher: MODS opens at once: MY MODS' sizes worked out as each is shown, not every mod's folder added up as it opens (1.6 s on the Vita's card)

## ONLINE: a launcher of its own (src/online)

- ONLINE: src/online, class Online: the join tabs, GAMES FOUND and a found game's DETAILS, HOST A GAME and BOTS, LIST's ADD A SERVER, with their state, out of the launcher; it reaches the launcher for what they share (the look, sounds, the keyboard, the frame, the saved servers, the bots) and reuses the UI's pieces; the same screens, pixel for pixel

## Launcher: no CURRENTLY PLAYING mark; OPTIONS on Square

- Launcher: CURRENTLY PLAYING (Square's MARK and CLEAR, its heading in ALL, the * by the game, its fixed version, playing.txt) is gone; the launcher opens on the game chosen last
- Launcher: Square opens OPTIONS from the game list (it was Triangle)

## MULTIPLAYER: src/network

- Multiplayer: ONLINE's launcher is MULTIPLAYER (class Multiplayer, engine::network), in src/network with the rest of the network's: the saved servers' list and screen, Wi-Fi, the player's screen, quick chat (still the games' launcher's screens, moved in bit by bit)

## Tabs: the current one in the font's own colour

- Tabs: the current one in the font's own colours (Doom's red, another font's own), the others dimmed; no red block

## MULTIPLAYER: ONLINE's own OPTIONS

- Multiplayer: ONLINE has its own OPTIONS on Square (YOUR NAME, YOUR ICON, SERVERS, QUICK CHAT, NET STATS, WI-FI; back: ONLINE); the launcher's OPTIONS no longer has MULTIPLAYER
- Multiplayer: LIST adds a server on SELECT (it was Square)

## Tabs: the current one in gold, the others dim; the list nearer them

- Tabs: the current one in Doom's gold, the others in a dim grey (V_Tone::Dim: their letters only, nothing dark behind them)
- Launcher: what a screen shows starts nearer its tabs (half the room under them)

## Launcher: the coordinator, with games/ and network/

- Launcher: src/launcher coordinates two sides, games/ (the game list and all it opens: its model, screens, mods, install, Freedoom, gallery, upload, validation) and network/ (MULTIPLAYER, from src/network); the shared pieces (look, keyboard, start-up, loading) and the updater stay at its root

## MY GAMES on Triangle; BOTS in ONLINE's OPTIONS

- Launcher: Triangle on the game list opens MY GAMES (back: the list); OPTIONS no longer has MY GAMES
- Multiplayer: CUSTOMIZATION's bots are BOTS in ONLINE's OPTIONS (back: there); OPTIONS no longer has CUSTOMIZATION

## OPTIONS as tabs; KEY BINDINGS from a list; no PREDICTION; ONLINE: AD-HOC and INTERNET

- Launcher: Square opens OPTIONS' tabs at once (GRAPHICS, SOUND, CONTROLS, LAUNCHER, SYSTEM); SYSTEM opens CACHE, GALLERY, UPDATE, HELP beside DEBUG OPTIONS and LOGGING; LAYOUT only in the game
- KEY BINDINGS: Cross opens a row's choices in a box in the middle (V_DrawChoices); no left/right
- CONTROLS: PREDICTION gone; prediction always on in a network game
- ONLINE: two tabs, AD-HOC and INTERNET; INTERNET searches this network, the saved servers (shown only if they answer) and the master server's list at once, with a TYPE column (NETWORK, SAVED, INTERNET); LIST's tab and ADD panel gone (SERVERS in ONLINE's OPTIONS)

## Vita: Wi-Fi network play

- Vita: a network (VitaNetwork): the system's Wi-Fi connection waited for, UDP sockets, the resolver, the broadcast; ONLINE's INTERNET, hosting and joining over Wi-Fi on the Vita (PSPs on the same network too); ad hoc not yet (no call to join a group in the SDK)

## Vita: the loading wheel and the melt at the UI's scale

- Loading wheel: drawn at the UI's whole-number scale (2x on the Vita, as before on the PSP)
- Melt (the game's and the loading screen's): its columns 2 units wide, falling 8 units a tic: the same time on the Vita's 960x544 as on the PSP's 480x272 (about 1.0-1.5 s, was 2.0-2.4 s)

## Vita: ad hoc with PSPs

- Vita: AD-HOC works: the system's PSP AD HOC dialog joins the group DOOMPSP; finds, hosts and joins games with PSPs (the app built UNSAFE)
- PSP: ad hoc on channel 1 when the settings say AUTOMATIC (a Vita and a PSP on AUTOMATIC did not meet), AUTOMATIC put back after
- PSP: WLAN power save off while ad hoc is up (on again after): ad hoc games ran at about 20 tics a second, commands late and in bursts
- Network games: the log's prediction line says packets a second out and in and the round trips
- Ad hoc (PSP and Vita): a send the radio cannot take yet (WOULD_BLOCK) is sent again, waiting 5 ms at most, not lost (in a PSP-Vita game: 8 packets a second out, 0 in, 720 ms); failed sends logged
- Vita: a search or game with the Wi-Fi not connected (lost, or after ad hoc) brings up the system's network dialog after 3 s, as the PSP does

## ONLINE: HOST first; no HOST in a game's INFO

- ONLINE: three tabs, HOST, AD-HOC, INTERNET: HOST sets up and hosts the game chosen in the list (over the connection of the tab it came from, CONNECTION changing it); START hosts, back to the list; after the game, back to ONLINE
- A game's INFO: no Square HOST (BOTS stays)
- Vita: Wi-Fi waited for 20 s (it reconnects by itself after sleeping); the system's network dialog not used (it crashed)
- ONLINE's HOST: its own GAME (the first row; Cross opens the list of every game and edition that plays, as MAPS and MY GAMES' lists), not the list's chosen one; kept (host_game)
- Vita: Wi-Fi not up after 3 s: the system's network dialog again, given the app's title as its communication id (empty, it had crashed), closed once connected

## HOST: GAMES, MAPS and MODS

- ONLINE's HOST: Cross on GAME (its hint, CHOOSE) opens three tabs, GAMES, MAPS, MODS: the game hosted, its level pack, its mods (the game's own choices, as its INFO's MAPS and MODS set them); L and R the tab, back closes them

## A game's INFO: BOTS is a tab

- A game's INFO: BOTS (offline, with bots) is its last tab (GAME, PROGRESS, MAPS, MODS, DEMOS, BOTS): its rows under the title, left and right change them, START plays; no Cross BOTS on GAME; after the game, back on that tab
- A game's INFO: GALLERY is a tab too (after BOTS): that game's screenshots (each new one kept with its game in SHOTS.TXT beside them; older ones only in OPTIONS: SYSTEM: GALLERY)

## Vita: no network dialog for Wi-Fi

- Vita: Wi-Fi not connected: waited for 10 s, then the search says NO NETWORK CONNECTION (connect in Settings: Network); the system's network dialog is not used (PSN mode crashed in its own thread three times, its communication id empty or the app's)

## ONLINE: the filter at the bottom

- The games found: the filter and how many it shows above the buttons (where SEARCHING FOR GAMES and NO GAMES FOUND are), Square FILTER among the buttons; the list from the top
- The games found's FILTER: TYPE too (ALL TYPES, NETWORK, SAVED, INTERNET: the master server's), kept (found_type)

## One popup, everywhere

- Popups: one design and one piece of code (V_Popup, V_DrawPopup) for all of them, the launcher's and the game's: what is behind dimmed, a dark box with a grey edge, a gold title, rows (a name and its value) or a list to choose from (NOW), the buttons in it; each popup's own text, rows, buttons, dimming and width. KEY BINDINGS' list, the MODS and ONLINE FILTER, the update question, the game's CHEATS and new-game popups

## ONLINE: OPTIONS is a tab; INTERNET's Square, FILTER

- ONLINE: four tabs, HOST, AD-HOC, INTERNET, OPTIONS (the player, servers, quick chat, bots, net stats, Wi-Fi: was Square); back from any to the list
- ONLINE: Square on INTERNET opens the FILTER, before a search too; no Square OPTIONS on HOST or AD-HOC

## The game's OPTIONS at the launcher's scale

- The game's OPTIONS (in a game): drawn at the launcher's UI scale, its tabs, rows, footer and popups the launcher's own pieces at the same size (2x on the Vita); its letters through the UI layer (V_UiPatch)

## The game's pictures fill the screen

- The game's whole pictures (the title, CREDIT, HELP, the end pictures: VICTORY2, ENDPIC, a UMAPINFO end picture) cover the screen, their middle kept, as the launcher's backgrounds (V_DrawPageFilled); the intermission's maps and the cast keep Doom's places (what is drawn over them)
