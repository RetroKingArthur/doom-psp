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
