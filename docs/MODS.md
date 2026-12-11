# Mods

A mod changes files of the game (pictures, texts, models, maps, battle data, sounds) without touching your ROM. The game reads its files
from the ROM's file system; a mod puts its own file in the place of a file of the same path. Turn mods on and off in
**Game > Mods...** (Shift+F4). Changes take effect after a restart (the window offers it), because the game reads many files only once.

## Where mods go

```
game/
  dbz.exe
  mods/                     made at the first start
    my-mod/                 one folder per mod; the folder name is the mod's id
      mod.ini
      data/
        etc/bandai.imp      replaces the game's file etc/bandai.imp
        script/EN/cf0/...   any other file of the game, same path
```

The paths under `data/` are the game's own paths, the same as in the `data` folder the installer extracts next to `dbz.exe`
(`game/data/data/...`, or `extracted/data/...` in a development tree): copy a file from there into your mod, change it, done.
Upper / lower case does not matter. A file under `data/` that the game does not have is ignored (the list says how many).

## mod.ini

```ini
name = Bigger logo
version = 1.0
author = Your name
description = One line about what the mod changes. More description lines are joined.
# optional:
game = BRPP, BRPE      # the release it is made for: BRPP / EU / Europe, BRPE / USA / US, or any (default)
needs = 0.5.0          # the lowest version of this game it works with
priority = 0           # load order, see below
```

Only `name` is needed (it defaults to the folder name); a folder without `mod.ini` is listed but not loaded.

## Rules

- **Load order:** lower `priority` first, then by folder name. When two mods change the same file, the later one wins; the list marks the
  other one ("taken over") and says how many of its files it lost.
- **Release and version:** a mod made for the other release (EU / USA) or needing a newer version of the game is shown greyed out
  ("does not fit") with the reason, and not loaded.
- **Saves:** a mod never writes into the save file. It only changes what the game reads from the card, so a save made with a mod stays
  loadable without it (the game's own save format is unchanged). Data a mod changes that the game keeps in the save (for example
  a character's stats once a game is started) stays in that save as the game wrote it.
- **Your ROM is never written.** The replaced files live in memory; the game sees a card with a changed file table.
- The bug report (*Help > Report a bug...*) lists the mods that were loaded.

## How it works

The DS card holds a file name table (folders and names -> file numbers) and a file allocation table (file number -> start and end on the
card). At the start the game reads every enabled mod's files, gives each one a place past the end of the ROM and changes its entry in the
allocation table. Card reads of the table and of those places are answered from memory (`src/core/mods.c`); everything else is read from the
ROM as before.

## Not yet

- **New files** (a file the game does not have): the game finds its files by number from its own code and data, so a new file is only
  useful together with changed game code. Planned with new characters.
- **New characters, new battles, new maps:** need changed game data tables and code hooks; planned on the roadmap (step 15).
- **Changed program code** (`arm9.bin` / `arm7.bin`): the program is recompiled to C when the game is built, so a mod cannot replace it.
