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
