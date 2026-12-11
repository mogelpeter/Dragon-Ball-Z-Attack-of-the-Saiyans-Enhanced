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

## Pictures: dbzpack

Most pictures of the game are packed (`.imp`, `.map`) or in the game's own raw format (`.img`). `dbzpack` (next to `dbz.exe`; in a
development tree `target/release/dbzpack`) turns them into PNG files and edited PNG files back, so no hex editor is needed:

```
dbzpack unpack data/data/etc pictures            every picture of a folder (or one file) to PNG, folders keep their layout
dbzpack pack data/data/etc/bandai.imp pictures/bandai.imp.png mods/my-mod/data/etc/bandai.imp
dbzpack info data/data/etc/bandai.imp            kind, size and colours
```

(Run it in the game folder; paths are relative to it.) `pack` takes the game's original file as its base and keeps everything of it
that is not the picture (header, the map data after a field / battle background). The picture must keep its size (the game cuts frames
out of it at fixed places).

- **Colours.** The DS shows 32768 colours (5 bits per channel); a picture has a palette of 256 (or 16) of them. A palette PNG as
  `unpack` writes it keeps its colour numbers: change colours in the palette or paint with them. Any other PNG (RGB, RGBA) is matched
  colour by colour to the picture's palette; a new colour takes a palette entry the original picture does not use, and when none is
  left `pack` says so (then reduce the colours or save it as a palette PNG). Colour 0 is see-through on most screens; fully
  transparent pixels of an RGBA PNG become colour 0.
- **Pictures with 32 colours** (`btl/res/win.imp`, `lose.imp`, `run.imp`, `menu/icon/menu_en.imp`): their own palette sits at the
  entries 224..255; the entries below come from the game's shared palette and show as grey in the PNG. Pixels may use them, but those
  colours cannot be changed with this picture.
- `pack` checks that the new file reads back to exactly the pixels you gave it. The packed data is not byte-equal to the game's
  (a different packer, the same format, about the same size); the game reads it the same way.

### Sprites (`.chr`)

Characters, enemies, field people and objects and menu icons are sprites (`dCHR`, `.chr`: `btl/ene`, `btl/pc`, `fld/chr/...`,
`menu/icon`). `unpack` writes them as a **tile sheet**: the 8x8 tiles in the file's order, 16 per row. The game puts several tiles
together into one part of a sprite (8x16, 16x32, 32x32 ...) and several parts into a frame; the sheet shows the tiles as they are stored,
so a bigger part appears as a strip of its tiles (a 16x32 part is 8 tiles in a row: rows of two tiles one after the other). Recolouring
works on the whole sheet; drawing over a part means drawing its tiles in that order.

```
dbzpack unpack data/data/btl/ene/ene010_01.chr pictures                  sheet of an enemy (palette 0)
dbzpack unpack data/data/btl/ene/ene010_01.chr pictures --palette 2      the same sheet in palette 2
dbzpack pack data/data/btl/ene/ene010_01.chr pictures/ene010_01.chr.png mods/my-mod/data/btl/ene/ene010_01.chr
dbzpack info data/data/btl/ene/ene010_01.chr                             tiles, palettes, size
```

- **Palettes.** A sprite has 1 to 16 palettes of 16 colours (colour 0 is see-through). All of them are in the PNG's palette: entry
  `p*16 + c` is colour `c` of palette `p`. Change a colour there to recolour everything drawn with it; this is the easy way to
  recolour a character or an enemy. Which palette the game uses where is not decoded yet: enemies with several palettes keep colour
  variants, menu icon files keep one palette per icon. `--palette N` shows the sheet in palette N (only how it looks: a tile stores
  colour numbers 0..15, the palette comes from the game).
- **Painting.** In a palette PNG paint with the colour numbers (any of the palettes' entries works, only `number mod 16` is kept). An
  RGB / RGBA PNG is matched to one palette (`--palette N`, default 0); a new colour takes a colour number no tile uses, transparent
  pixels and the colour of entry 0 become colour 0.
- The sheet keeps its size (same number of tiles); the animation data (which tiles make which frame) is kept as it is.

dbzpack needs the game program (`arm9.bin` from your ROM, in the game's `data` folder) for the packed formats and finds it by itself;
`--arm9 <file>` names it. It never reads or writes the ROM.

## Texts: dbzpack texts

The dialogue, names and place names are in the game's scripts (`script/<language>/.../*.sb`: `EN`, `FR`, `GR`, `IT`, `SP`; the USA
release has `US`). `dbzpack texts` writes all texts of a folder of scripts into one text file (UTF-8, any editor), `texts-pack` writes
the scripts whose texts you changed into your mod:

```
dbzpack texts data/data/script/EN english.txt
   (edit english.txt)
dbzpack texts-pack english.txt data/data/script/EN mods/my-mod/data/script/EN
```

The file has a `[script]` line for every script and a line `number = text` for every text in it:

```
[cf1/c00/c0001_00.sb]
9 = Launch
10 = <p>Come on, everyone!<n>Master Roshi's waiting for you!<k><p>We're done packing the food ...<k>
```

- Change only the text after `=` and keep the number: the script names its texts by number. Lines you delete or leave alone stay as
  they are; only scripts with a changed text are written.
- **Tags:** `<p>` starts a new text box, `<n>` a new line, `<k>` waits for a key, `<c=#rrggbb>` ... `<c>` colours a part, `<w=45>`
  pauses. A box holds about three lines of ~30 letters; the game does not wrap a line that is too long.
- **Letters:** the game's character set is Windows-1252 (all of English, French, German, Italian and Spanish, plus `œ ’ “ ” … €`);
  another letter is refused with its line number. `\\` is a backslash and `\xNN` a raw byte.
- Some lines are names the code uses (`kuririn`, `bam01_00`, `TreasureInit_bam00()`): change only the texts you see in the game.
  Japanese developer notes in the scripts are left out of the file.
- A text may be longer than the original: the string table then moves to the end of the script (nothing else in it changes).

## Battle data and battle / menu texts: dbzpack bdat

`btl/bdat/<language>/bdat.bin` is the game's battle database: 35 tables of enemies (`enemy_param`, `boss_param`: level, HP, KI,
strength ..., zeni, EXP, AP, items, attacks, resistances), the fighters (`player_param`: start values and level-up gains), items and
equipment (`Use_Item`, `Btl_Acc`, `Pt_Eqp`, `Key_Item`: prices, effects), skills and passives per fighter (`skill_goku`,
`passive_goku`, ...), combos, and the texts of battles and menus: names of characters and enemies (`character_name`), item names and
help (`use_item_mes`, ...), battle messages (`btl_mes_SYS`, `btl_mes_ITM`, `btl_mes_BLAST`), tutorials, quest log, place names, shop
talk (`cf_mes_*`). `dbzpack bdat` writes one tab-separated file per table (`.tsv`, UTF-8: opens in any spreadsheet or text editor),
`bdat-pack` writes the new `bdat.bin` into your mod:

```
dbzpack bdat data/data/btl/bdat/EN/bdat.bin battle-EN
   (edit battle-EN/enemy_param.tsv, battle-EN/character_name.tsv, ...)
dbzpack bdat-pack battle-EN data/data/btl/bdat/EN/bdat.bin mods/my-mod/data/btl/bdat/EN/bdat.bin
```

- The first line of a table names its columns, the first column is the row number. Change values, keep the row numbers. Only the
  tables (`.tsv` files) in the folder are read, and in them only the columns given: delete files and columns you do not change.
- **Numbers** must fit their column (e.g. `lv` 0..255, `hp` up to 4294967295, signed columns such as resistances -128..127); a value
  outside is refused with the line and column. **Texts** use the same tags and letters as the script texts (above); `\\` is a
  backslash (the game's own colour codes look like `\\1P3`), `\xNN` a raw byte. Names point into text tables by number
  (`name_id`, `help_id`: rows of `character_name`, `use_item_mes`, ...).
- **New rows** go right after the last one (row number = number of rows) and start as a copy of the last row. The game only uses a
  new row when something refers to it (for example a new text row named by a changed `name_id`).
- The whole file must stay within 128 KiB (the game's buffer for it; the English file is 101 KiB): `bdat-pack` refuses a bigger one.
- Spreadsheets: save as *Text (tab-separated)*; UTF-8 or Windows-1252 both work, quoted cells (`"..."`) are read.
- Each language has its own `bdat.bin` (`EN`, `FR`, `GR`, `IT`, `SP`, the USA release `US`): change the one of the language you play.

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
- **Other formats** (maps' extra data, sounds) have no unpack tool yet: replace them as whole files. Sprites: the frames (which
  tiles make a part, where parts sit, the timing) cannot be edited yet, and a sprite cannot get more tiles.
- **Changed program code** (`arm9.bin` / `arm7.bin`): the program is recompiled to C when the game is built, so a mod cannot replace it.
