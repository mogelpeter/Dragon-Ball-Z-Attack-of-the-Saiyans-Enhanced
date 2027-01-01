# Mods

A mod changes or adds files of the game (pictures, sprites, texts, battle data, scripts, maps, sounds) without touching your ROM. It can hold
whole files, or only what is different: single cells of the battle tables, single texts, single functions of a script. Turn mods on and off in
**Game > Mods...** (Shift+F4). Changes take effect after a restart (the window offers it), because the game reads many files only once.

## The mod editor

**Game > Mod editor** (or **E** in the list of mods, Shift+F4) opens the editor in your browser. It makes the files described in this guide for
you, so you need no other tool and no knowledge of the formats. Make a mod, pick what you want to change, save, and start the game again.

| Page | What you can do there |
|---|---|
| Sprites | Draw on any frame of a character, an enemy or a thing, play its animations, change its colours, load a picture from another program, save it as a new sprite |
| Pictures | Faces (put together from body, clothes, mouth, eyes and hair), pictures of the story and the attacks, titles, backgrounds of fights |
| Maps | Put new people with a talk, a question or a fight on a map, add doors to other maps, paint the picture, paint the ground: where one can walk, shadow, what hurts, what lies before the figures |
| Dialogue | Search in all texts of the game and change them, with a view of the message box |
| Battle values | Enemies, bosses, items, skills and prices as a table; also relative, such as `*2` |
| Scripts | The game's functions as text, and your changes to them, for everything else ([Scripts](#scripts)) |

- The editor works with the files the installer made from your ROM and writes only into your mod's folder. It runs on your PC only: the page is not
  on the internet, nothing is sent anywhere, and it ends by itself a minute after you close the page.
- It can be started by hand, too: `dbzpack edit` in the game folder, or `dbzpack edit <game folder>`. With `--no-browser` it only prints the address.
- Texts, battle values, people, doors and plain changes of colours become small text files without anything of the game. Drawings (`data/`) are whole files
  of the game with your changes, and a changed function in `scripts/` holds the game's own function: think of that before you share them.
- People and doors: six new people and eight doors for a map. They are there in every chapter. `editor/people.tsv` is the editor's list,
  `scripts/editor-people.txt` is made from it. When two mods put people on the same map, they can take each other's place. Losing a fight ends the game as everywhere.
- Not in the editor: animations with new frames or pieces ([dbzpack frames](#sprites-chr)), attacks of enemies, transformations, sounds, bigger maps.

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
        btl/ene/ene900_01.chr   a new file, see "New files"
      tables/enemy_param.tsv    single cells of the battle data, see "Tables"
      texts/EN.txt              single texts of the scripts, see "Texts"
      scripts/anything.txt      functions of the scripts, changed or new, see "Scripts"
      sprites/anything.txt      colours, own pictures and marks of sprites, or a copy as a new one, see "Sprites as text"
```

A mod needs only the parts it uses. `tables/`, `texts/`, `scripts/` and `sprites/` are better than whole files where they are enough: they work with both
releases and all languages, several mods can change the same file, and they hold nothing of the game.

The paths under `data/` are the game's own paths, the same as in the `data` folder the installer extracts next to `dbz.exe`
(`game/data/data/...`, or `extracted/data/...` in a development tree): copy a file from there into your mod, change it, done.
Upper / lower case does not matter.

## Mods that come with the game

They are put into the mods folder once, turned off. They are also small examples to look at:

| Mod | What it does | Made with |
|---|---|---|
| Developer room | Hold SELECT while Kame House loads: the developers' test room (maps, events, fights, items, party) | a script |
| Quick training | Skills cost half the AP, fights give twice the EXP and AP | tables |
| Hard mode | Enemies and bosses have half as much HP again, hit harder and are a bit quicker | tables |
| Story mode | Enemies and bosses have a third less HP and hit softer | tables |
| Generous bosses | Bosses give three times the zeni and AP and half as much EXP again | tables |
| Majin Buu | A new boss: from level 20 on the turtle at Kame House asks whether you want to face him | a sprite, tables, a script |
| Super Saiyan | Goku gets a second transformation next to Kaio-ken (his Kaio-ken must have level 5): stronger, three turns, 120 KI, golden hair and aura. With the Spirit Bomb at level 3 he can go on from there to Super Saiyan 2: stronger again, 150 KI, upright spikes, blue lightning | a form, sprites, tables, a script |
| Dream fights | The turtle offers fights for a strong party: Broly, two Saiyans at once, the Great Ape, Pilaf's gang, and a machine that is in the game's files but in no fight | a sprite, tables, a script |

Losing one of the turtle's fights ends the game as any lost fight does, so save before. *Majin Buu* and *Dream fights* both speak through the turtle.

A mod of these you delete does not come back.

## New files

A file under `data/` that the game does not have is added to the game's file list. The game opens it when something names it: a table (a new
enemy's `file`), a script (a new map), a changed file. Names: plain letters, digits and signs, up to 127 per folder or file name.

The effects of the enemies' attacks (`ef/esd/pe013_001.esd` and `.evd`) lie together in one archive of the game (`etc/pe.zea`); a file of such a
name in `data/` takes its place in there.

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
with = super-saiyan    # the folder of a mod this one needs: it is turned on together with it
```

Only `name` is needed (it defaults to the folder name); a folder without `mod.ini` is listed but not loaded.

## Tables

`tables/<table>.tsv` changes cells of the battle database. The tables, their columns and rows are those `dbzpack bdat` writes (see "Battle
data" below); the first line names the columns you use, the first column is the row number. For example `tables/enemy_param.tsv` (tabs between
the cells):

```
row	hp	exp
0	1500	*2
12	/2	+=500
*		*1.5
```

- A cell is a number, or a change of the number that is there: `*2`, `*1.25`, `/2`, `+=5`, `-=5`. Times and divided by leave 0 and negative numbers
  alone (0 often means "none") and never make a 0; results stay inside what the column can hold.
- An empty cell changes nothing; `""` in a text column empties the text.
- The row `*` means all rows. It works on the numbers as the lines above and the mods before left them.
- The row after the last one is new and starts as a copy of the last row. New enemies need a `file` that begins with `ene` and has at most 15 letters.
- The file is used for every language. Texts: a column `text` for all languages, or `en`, `us`, `fr`, `gr`, `it`, `sp` for one each. In
  `tables/EN/<table>.tsv` it is only for that language.
- The whole database must stay within 128 KiB (the English one has 101).

### Attacks of an enemy

What an enemy's attacks do is not in the tables but in two files with one record for each line. A new enemy on an empty line has none and
hurts nobody. `tables/boss_moves.tsv` (lines of `boss_param`) and `tables/enemy_moves.tsv` (lines of `enemy_param`) give it those of another:

```
row	like
44	38
45	enemy 12
```

Line 44 attacks like boss line 38, line 45 like line 12 of `enemy_param`. The attacks follow the marks in the sprite's frames (below), so take
those of an enemy that moves alike. In scripts an enemy's number is its line of `enemy_param` + 1, or its line of `boss_param` + 174; `name_id` is
the line of `character_name` + 1. Lines 44 to 54 of `boss_param` are free.

## Texts

`texts/EN.txt` (or `texts/EN/<any name>.txt`; `FR`, `GR`, `IT`, `SP`, `US`) changes texts of the scripts, in the format of `dbzpack texts` (below):
`[script]` lines, then `number = text`. Only the lines you want to change have to be in it; lines equal to the game's are skipped, so a mod with a
few changes works together with others.

## Scripts

Everything that happens in the field and in special fights is a script (`script/<language>/.../*.sb`): who stands where, talks, doors, events, which
fight starts. A path the game does not have makes a new script (`[script/*/cf1/c90/c9001_00.sb]`: one for every language; `Cf.MapJump("c9001_00", 0, 0, 0, 0, 0)` goes there).
A language that has this new script already keeps its own. It needs a `function main:` and brings all functions it uses; several such lines in a row share what stands below them. `dbzpack script` shows what they do, in the language a mod is written in:

```
dbzpack script data/data/script/EN/cf0/kam/kam01_00.sb kame-house.txt
dbzpack script data/data/script/EN scripts                              all of them
```

`scripts/<any name>.txt` in a mod changes them. The developer room, complete:

```
[script/*/cf0/kam/kam01_00.sb]
before main:
    if Pad.Press() & 4:                             # 4 = SELECT
        System.FadeOut(0)
        Cf.MapJump("dbg01_00", 0, 193, 179, 0)      # map, 0, place, direction
        wait 100
        stop &main
```

- `[path]`: the script, `*` and `?` stand for anything (`script/*/...` = all languages). Several `[path]` lines may follow each other. A script the
  game does not have is made new from what stands below it.
- `before name:` runs before the function of the game, `replace name:` instead of it (`original()` in it calls the game's one), `function name:` is a new
  function. The game's own code is never moved or cut, so several mods can change the same script, even the same function.
- What belongs together is indented, `#` starts a remark.

| | |
|---|---|
| Values | `5`, `-3`, `0x1F`, `"text"`, `arg0` `arg1` ... (what the function was given), `g12` (the script's variable 12), `g[x]`, `&name` (a function), `none` |
| Variables of your own | `var x = 1`, `var list[4] = 1, 2` before the functions; then `x`, `list[2]` |
| Calculate | `+ - * / % & \| ^ << >>`, `== != < <= > >=`, `and` `or` `not`, brackets (`not x == 5` means `not (x == 5)`) |
| Set | `x = 5`, `x += 1`, `x -= 1` |
| Decide | `if ...:` `elif ...:` `else:`; `switch x:` with `case 1, 2:` and `case else:` |
| Repeat | `while ...:`, `break`, `continue` |
| Functions | `Cf.MapJump(...)` = one of the game, `name(1, 2)` = one of the script, `return x` |
| At the same time | `start &name` runs a function beside this one, `stop &name` ends it, `wait 30` lets 30 frames (half a second) pass, `end` ends this one |

- The names of the game's functions and how they are used are best looked up in what `dbzpack script` writes. A name the game does not have, or too few
  arguments, is refused with the line number.
- A script of a map can have 32 KB, a script of a fight (`script/bat/`) 8 KB; the game has no more memory for them.
- `System.SetFlag(n, 1)` and `System.GetFlag(n)` remember things in the save. The game leaves 2700 to 2999 (yes or no) and 3700 to 3800 (numbers up to 255) free; 2700 to 2726 and
  3700 to 3706 are kept for a story mod that is being made.
- `Pty.CheckBtlMember2(n)` gives the place of a fighter in the group (1 to 3 in front, 4 to 8 behind, 0 = not in it), so a script can put the group back with `Pty.SetPartyMember`.
- A script mod can change the story's progress, and that is saved. Try it with a copy of your save.

## Sprites as text

`sprites/<any name>.txt` changes a sprite of the game, or makes a new one out of it, without a picture file (`[a.chr, b.chr]` does the same to several):

```
[btl/ene/ene221_03.chr = btl/ene/ene221_02.chr]
colour 9 = F48CBC
picture horn
    .11.
    1221
    1221
put horn at -4 -12 mark 1
```

| Line | What it does |
|---|---|
| `[file.chr]` | the lines below change this sprite |
| `[new.chr = file.chr]` | the lines below change a copy; the old one stays as it is |
| `colour 9 = RRGGBB` | colour 9 of palette 0; `colour 2:9 = ...` of palette 2 |
| `palette 2 = 0` | one more palette, a copy of palette 0 (the number must be the next free one) |
| `hair 4 5 = 3 2` | gives the hair a colour of its own: light and dark colour of the hair, the number it gets, the number that takes over what had it before. Colour 3 then looks like 5 in all palettes until you change it. Needs mark 1 above the head |
| `recolour 3 4 = 9 10` | every pixel of these colours gets the other ones. Optional: `box x1 y1 x2 y2` (counted from `mark n`, without it from mark 1), `spots p`, `stripes h`, `solid` (only the inside of a patch), `animation n`, `frame n` or `n-m` |
| `cut <light> <dark>` | takes hair of these two colours away, the outline of the head stays. Optional: `mark n`, `reach n` |
| `animations = 0 4 5 ...` | the animations again in this order, also twice or left out |
| `picture <name>` | a picture of your own, the rows below it: `1`-`9`, `A`-`F` = the sprite's colours, `.` = see-through, at most 64 x 64 |
| `put <picture> at <x> <y>` | puts it into the frames. Optional: `mark n` (the place counts from this mark, frames without it are left out), `animation n`, `frame n` or `frame 3-9`, `palette n` (only seen while the sprite has this palette), `behind`. The last line that fits a frame counts |
| `mark <n> at <x> <y> animation <n>` | sets a mark in all frames of the animation, or in one with `frame <n>` at the end |

A `put` or `mark` line that fits no frame is reported in the mods list. `dbzpack frames` shows a sprite's animations, frames and marks. Mark 1 is above the head, 5 starts an attack, 10 to 13 are its parts, 15 is the
place on the ground. An attack without these marks does nothing.

## Transformations

`forms/<any name>.txt` gives a fighter one more special attack that powers him up as Kaio-ken does: changed values for some turns, colours and an aura of
his own, afterwards he is exhausted. `character = goku`, `gohan`, `pikkoro`, `kuririn`, `tenshin` or `yamcha` as the first line says whose forms these are (Goku without it).
For each fighter one file counts (the last one read).

```
[Super Saiyan]
like = 6
needs = skill 6 level 5
palette = 2
aura = FFC400
[Super Saiyan 2]
needs = skill 6 level 5
needs = skill 7 level 3
palette = 3
aura = FFD820
sparks = 58B8FF
name = 148
help = 149
```

The second form stands in the same place of the list while he is in the first, and so on, up to five. It uses the second level of the attack (`use_mp2`,
`effpow2`, `effturn2` ...), its turns begin anew, and he is exhausted only once, at the end.

| Line | What it means |
|---|---|
| `like` | first form only: the special attack (6 = Kaio-ken, 7 = Spirit Bomb) whose effects and sounds it uses |
| `needs` | it is in the list of special attacks once this skill has this level; up to three such lines |
| `needs = flag n` | instead of a skill: a flag of the story (1 to 3499) that a script has set |
| `or = flag n` | this flag alone is enough, whatever `needs` says; up to three such lines |
| `direct = 1` | he can go straight to this form, without the ones before it |
| `palette` | the palette of his sprites (`btl/pc/bat_goku_02.chr` to `_05.chr`) while he is transformed; add it with `sprites/`. Every form has its own |
| `aura` | the colour (RRGGBB) of the flames around him, made from the game's red ones. Without it he has none. All mods together have room for about 20 colours of flames and lightning; forms beyond that keep the red flames |
| `sparks` | the colour of lightning around him, only together with `aura` |
| `name`, `help` | from the second form on: the lines of `btl_mes_BLAST` with its name and explanation |

Another hair style: draw it as a `picture` in `sprites/` and `put` it with `palette 3`, then only the form with this palette has it.

The rest is made as for other mods: line 7 of `tables/skill_goku.tsv` (`skill_gohan` ... for the others; name, KI, `efftype` 7, values in per cent, turns) and the scene, a new script
`script/bat/blast/goku/goku103.sb`. The mod *Super Saiyan* that comes with the game is a complete example. Without the mod a save goes on as usual.

### New clothes

Clothes from number 10 to 31 are new ones: add `btl/pc/bat_gohan10.chr` and `fld/chr/pc/gohan10.chr` (in `data/`, or as copies in `sprites/`), then a script dresses him with
`Cf.PcCloth(1, 10)` (fighters from 0). The menus show him in usual clothes, and without the mod he wears them as well.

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
- **More tiles:** keep the width and add rows of 8 pixels below the sheet. The old tiles keep their numbers, the new ones follow. They are used by
  the frames, which `pack` keeps as they are:

```
dbzpack frames data/data/btl/ene/ene010_01.chr frames                    every animation as a picture, its frames side by side
dbzpack frames data/data/btl/ene/ene010_01.chr frames.txt                the animations as text
dbzpack frames-pack frames.txt data/data/btl/ene/ene010_01.chr mods/my-mod/data/btl/ene/ene010_01.chr
```

```
[0]                                  animation 0
frame 12                             how long it is shown, in steps
    32x32 tile 0 at -16 -40          its parts, the front one first: size, first tile, place (0 0 is where the figure stands)
    16x8 tile 16 at 4 -8 flip-x      also: flip-y, glass (half see-through)
    mark 1 at 0 -20                  a place the game looks up, such as where an effect starts
```

Animations can be added at the end; the game asks for them by number, so none may be missing. To change tiles and frames, give the `.chr` that `pack`
wrote to `frames-pack` as its original.

### Faces and archives (`.bst`, `.ima`, `.a`)

The faces of the dialogue (`fld/bup/*.bst`), the pictures of events and special attacks (`btl/cut`, `fld/cut`: `.ima`) and the clothes' icons
(`menu/icon/sp_cloth*.a`) hold several pictures in one file. `unpack` makes a folder of PNG files, `pack` takes that folder; pictures you delete from it
or do not change stay as they are:

```
dbzpack unpack data/data/fld/bup/annin.bst faces
dbzpack pack data/data/fld/bup/annin.bst faces/annin.bst mods/my-mod/data/fld/bup/annin.bst
```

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
- A text may be longer than the original, but the script must stay below the size the game has memory for (see "Scripts").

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

## Sharing a mod

**Shift+F4**, choose the mod, **S**: the game packs it into `shared/<folder>.zip` and asks where to post it: the support channel on
[Discord](https://discord.gg/Vb48qwrg9B), the [form on GitHub](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/issues/new?template=share-a-mod.yml), or nowhere. Nothing is sent by itself. If you want, it can become part of the game, with your name in the credits.

- Only what the game or the editor reads goes in, and a readme, credits, license or changelog (`.txt`, `.md`) beside `mod.ini`. Lines in `texts/` and cells in
  `tables/` that are just like the game's are taken out. Links and hidden files stay out.
- Of a changed file of the game only your changes are packed: `data/<path>.diff`. The game and the mod editor put them together with the player's own
  original, so such a mod works on the same release (Europe or USA) only. A whole file with the same name beside it wins.
- Share only drawings, texts and ideas of your own.

## Rules

- **Load order:** lower `priority` first, then by folder name. When two mods have the same file in `data/`, the later one wins; the list marks the
  other one ("taken over") and says how many of its files it lost. `sprites/`, `tables/`, `texts/` and `scripts/` of all mods add up; they work on the file as the
  mods before left it.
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
allocation table; for new files both tables are built again. Card reads of the tables and of those places are answered from memory
(`src/core/mods.c`); everything else is read from the ROM as before. Tables and texts are worked into the game's files by `src/core/modtables.c`, script
changes are translated to the game's own script code by `src/core/modscript.c`, sprites are changed by `src/core/modsprite.c`. If something of a mod does not work, the list says what and in which line.

## Not yet

- **New playable characters:** the game's program knows its six fighters by number; tables and scripts alone cannot add a seventh.
- **Other formats** (sounds, the extra lists some maps have) have no unpack tool yet: replace them as whole files.
- **Changed program code** (`arm9.bin` / `arm7.bin`): the program is recompiled to C when the game is built, so a mod cannot replace it. Patches for
  the whole ROM (`.xdelta`, `.ips`) that change the program do not work either; what they change in files can be made as a mod.
