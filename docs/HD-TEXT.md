# HD text (work in progress)

Goal: draw the game's letters again at full resolution with TrueType fonts in Enhanced mode, like sackchief's DQIX Enhanced (`docs/HD-TEXT.md` there). The game runs exactly the same; only the picture changes. This file records what was found so far and the plan.

## How the game draws text (EU build, found 2026-12-09 with the debug aids below)
- **Dialogue and menu text lives on its own layer: BG1 of engine A (top screen) and of engine B (bottom screen).** Rendering one layer at a time (`DBZ_LAYERS=02`) shows only the letters (and button icons like the (A) in "Next"); BG2 holds the box frame, BG3 the picture behind.
- BG1 is a *tile canvas*: 32 x 24 tiles of 4 bit, tile number = 24 * column + row + 64 (column-major), char base and map base both 0, so the 24 KiB of tile data sit at VRAM + 0x2000 (`0x06002000`).
- The canvas is built in **main RAM at 0x020A17B8** (24 KiB) and copied to VRAM by **DMA0** (`sad 020A17B8, dad 06002000, 0x1800 words`) when it changed.
- The letters are plotted **byte by byte into that RAM canvas by one routine, `0x02008318`** (EU): `push {r3-fp, lr}` ... it reads a **2 bit per pixel anti-aliased glyph bitmap** (4 coverage levels, so the game's font is already smoothed at DS resolution), merges it into 4 bit pixels (nibble read-modify-write `strb r3, [r5, r4, asr #1]` at 0x02008440) using two small lookup tables at `r0 + 4` / `r0 + 8` (the shade -> palette nibble tables). Arguments: `r0` = glyph / palette context (`[r0]` = bytes per glyph), `r1` = canvas descriptor (`[r1]` base, `[r1+4]` row stride, `[r1+8]` tile stride, `[r1+0x10]` glyph data base, `[r1+0x14]` / `[r1+0x16]` width / height), `r2` = x in pixels, `r3` = y (tile row), glyph index on the stack (`[sp+0x38]` after the prologue).
- Fonts: `data/latin0.fnt`, `data/latin1.fnt` (glyph tables). Button icons and some labels are probably separate pictures (like the DQIX "labels").

## Debug aids (all in the repository)
- `DBZ_LAYERS=<hex mask>`: render only some layers (bit n = BG n, bit 4 = OBJ).
- `DBZ_TILEDBG=<bg>,<y>`: prints, for engine A at screen row y, the tile number and the VRAM addresses of the map entry and tile data of every 8th pixel.
- `DBZ_VW=<lo>,<hi>` (hex bus addresses) with `DBZ_VWFRAME=<frame>`: prints the first 60 non-zero writes into that range after that frame, with the value, `r0-r3`, the last six lifted blocks and the DMA registers (this is how the DMA and the glyph routine were found; run `dev/bin/boot.exe` through `python dev/route.py`).

## How it works now (Graphics > HD text, `hd_text` in settings.ini, needs a system TrueType font)
1. **Entry / exit hooks** (armlift): the glyph routine is found by its first eight instruction words (the same in the EU and USA builds); `rt_glyph_hook` runs at its entry and `rt_glyph_done` at its one unconditional `pop {r3-fp, pc}`. They record the call (`x`, `y`, character = the ASCII code on the stack, cell size) and snapshot the glyph's cell before, diff it after: **every canvas nibble the routine changed is tagged with the glyph instance** (`src/core/text.c`). Only printable characters (33-126, 161-255) are tagged; button icons and spaces stay as the game drew them.
2. **Canvas to layer**: DMA transfers of at least 4 KiB from main RAM to VRAM are noted, so a BG1 tile pixel in VRAM maps back to its canvas nibble. A tag is valid while the displayed pixel still has the value the glyph routine wrote; a letter is *alive* while 70 % of its pixels are valid.
3. **Compose** (`rt_render_screens`): the engine is rendered twice, normally and without the tagged pixels. The hi-res picture (hs times the DS size; 4x when only HD text is on, the 3D resolution otherwise) is the one without the letters, enlarged; the 3D layer comes from the hi-res 3D pass as before. `rt_text_draw` then draws every live letter with `stb_truetype` (`src/third_party`, public domain / MIT): em size = the cell height, horizontally fitted to the game's own advance width (`data/latin0.fnt` / `latin1.fnt`, one byte per character), baseline at 78 % of the cell, colour = the pixel of the cell that differs most from the picture without letters.
4. Fonts: the first of `DBZ_FONT`, Segoe UI, Arial (Windows), DejaVu Sans, Liberation Sans, Noto Sans (Linux) that loads. Only trusted system fonts are read (stb_truetype does no range checks).

Verified (headless, EU and USA): the dialogue boxes, name tags, bottom-screen labels ("Skip", "Ffwd", "Next", "Menu", "Capsule help display"), and that button icons stay intact; `dbz.exe` runs at 60 fps with HD text on (title screen). Not done yet: battle messages (3D textures), labels that are pictures, text that is not drawn through the glyph routine, an own font shipped with the game (sackchief ships Nunito / Merriweather, OFL), the exact baseline / size per font by comparison with a reference.

## Battle messages (2026-12-09)
The message bar at the bottom of the top screen in a fight is ordinary BG1 text, drawn through the same glyph routine, but **the whole line is redrawn every frame** and the blue name is a second pass over letters that were first drawn in the normal colour. A redraw that writes the value a pixel already has changes nothing, so the pixel keeps the tag of the first-pass letter, which is no longer alive; those few pixels showed up as raw DS pixels next to the HD letter (under "brigand", on accents). Fix: a pixel with a matching tag also counts as text when it lies inside the cell of a live letter (`cover` in `text.c`, rebuilt every frame in `rt_text_begin_frame`). Test: the max-level save, `dev/max-battle.route`, `DBZ_RENDERFROM=9440 DBZ_HDTEXT=1 DBZ_SCALE=4`, hi-res dumps at frames 9722 / 9735 / 9760 / 9790. Note: the headless harness only renders on screenshot frames, so the per-frame bookkeeping (which the window does every frame) never ran between shots; `DBZ_RENDERFROM=<frame>` renders every frame from then on.

## Outline and shadow passes

The game outlines text by drawing a letter several times 1 px apart (glyph log of the battle panel: "G" at (89,8), (88,9), (90,9), (89,10), then the fill at (89,9)). `rt_text_draw` treats an instance as a pass when the same letter is drawn again at most 1 px away within the next 48 glyphs; the last instance is the letter. Its earlier passes give the outline colour (the most frequent colour of pixels they still own) and their directions: 3 or more directions = an outline ring of (S+1)/2 hi-res pixels, 1 or 2 = a shadow in those directions. The letter colour is the most frequent colour of the pixels the letter itself still owns. The cover area of a live letter is one pixel larger than its cell, so the pass pixels outside the cell are left out of the hi-res picture.

## Battle panel: the blit and picture digits (2026-12-11; the digits were taken out again the same day, see below)

The panel on the bottom screen in a fight (name, LV, HP, KI) is in the same BG canvas, but only the name goes through the glyph routine. The numbers are
**copied by a canvas blit** (`0x02008880` in the EU build, found by its first eight instruction words in both builds): `r0` canvas, `r1` x, `r2` y, `r3` width,
`[sp]` height, `[sp+4]` source (4 bit rows, eight pixels a word), `[sp+8]` the source's row length in pixels. The source is a 256 px wide UI picture whose first
row holds the digits `0`-`9` and `/` as 8 x 8 cells (a 5 x 5 block digit with a 1 px outline), so a digit is recognised by the pixels of its cell (FNV-1a of
the 32 bytes), not by an address. armlift hooks the blit's entry (`rt_blit_hook`) and its `pop {r4-fp, pc}` (the same finish as a glyph); a digit becomes a
letter instance like a glyph, drawn with a bold system font (Segoe UI Bold, Arial Bold, DejaVu Sans Bold, ...) fitted to its fill pixels, with an outline in
the colour of its outline pixels. A letter drawn into a cache by the glyph routine (a descriptor that is not the 768-byte-column canvas) is remembered too,
so a blit of such a cell becomes that letter.

**Redraws reuse their instance.** The HP / KI numbers are blitted again every frame. Each redraw used to take a new instance id, and after ~8000 ids
(a few seconds) letters drawn only once (the name, LV) fell out of the table and showed as DS pixels again. A letter drawn at the place, size and character of
an instance that is still known (owning a pixel of the cell, or among the last 1024) now reuses it, and an instance's pixel count is the number of pixels it
owns after each drawing (outline passes and fill take pixels from each other on every redraw). Debug: `DBZ_BLITLOG=1` lists every blit and what it was
recognised as; `DBZ_VWDEPTH=<n>` makes `DBZ_VW` print n lifted blocks of history.

## Picture labels and "Victory!!" (2026-12-11)

**Labels.** `LV` / `HP` / `KI` (battle panel, bottom screen) and `LV` / `NEXT` / `AP` / `+` and the title "BATTLE RESULTS" (result screen, top) are cells of a
UI picture copied by the canvas blit into a second canvas (`0x02266000` / `0x02260000`, shown on BG2). The blit hook hashes the source rows (FNV-1a of the
4 bit pixels, any size up to 256 x 64; `DBZ_BLITLOG` prints it) and a small table maps hash + size to a word (`labels[]` in `text.c`). A label is an instance
like a picture digit (`mono`, `ch` = `LABEL_CH` + its index) and is drawn by `draw_mono` as a word: bold font, the ink box fitted to the pixels it owns
that are not its outline (a word fills its picture's width), outline in the colour of its edge pixels. The 2D renderer now looks for canvas letters on
every BG layer (`text_canvas[engine][layer]`), not only BG1; `rt_text_draw` runs per layer, lowest first, with that layer's scroll.

**"Victory!!".** The banner after a won fight is a 3D polygon with a 128 x 32 A3I5 texture of the word. In the hi-res 3D pass a texture whose raw bytes hash
to a known word (`tex_words[]` in `gx.c`; `DBZ_TEXHASH=1` lists the hashes of the textures used) is sampled from a replacement built once at the pass's
scale (`rt_text_label_texture`): the word in the bold font, leaned (italic), each row in the colour of the game's fill row (its gradient), with an outline
ring in the colour of the shape's edge. Only with Enhanced mode (the 3D layer is not redrawn at hi-res without it).

**Kept original on purpose (owner decision):** every number that is a picture: the damage numbers and the "TOTAL" count (objects: 8 x 8 / 16 x 16
digit cells), the HP / KI / LV numbers of the battle panel and the numbers of the result screen (blitted digit cells: the blit hook no longer turns
them into letters; `draw_mono` is used by the labels only), and the word "TOTAL" (3D texture). Debug: `DBZ_OAMLOG=1` lists the objects shown with the hash and the pixels of each; `DBZ_POLYDUMP=<frame>` counts the harness frame;
`DBZ_INSTLOG=1` lists the letter instances drawn each frame. Note: a counter that rolls every frame (the result screen) can show a DS pixel for one frame,
because the picture comes from VRAM, one frame behind the canvas in RAM.

## Letters mixed up with older ones (2026-12-13, issue 5)

Redraws reuse a letter's instance id, so the ids say nothing about the order of drawing any more. Three rules still relied on it:

- **Outline passes** were "the same letter 1 px away within the next 48 ids". A letter at a place where an earlier page had the same letter 1 px beside it counted as a
  pass and was not drawn ("Mas er"); passes and letter with ids far apart lost each other (thin letter, no outline). The game always draws the passes of a letter one right
  after the other (checked in the story, menus and battles), so they are now linked while they are drawn (`note_letter`, direction kept in `Inst.mono` bits 4-7).
- **The background under a letter** (`bef`) was kept only if the pixel's old id was near: otherwise the black outline became the "background" and showed as DS pixels.
  Now it is kept whenever the pixel still shows the letter that was there.
- **Tags outlived their letters.** A picture blitted over old text (digits, portraits, the ki gauge) kept the tags where the colours happened to be equal: holes in the shape
  of the old letters, or a ghost letter on top. A blit that is not a letter, and an icon of the glyph routine, now clear the tags it covers, and a tag whose pixel was
  overwritten is dropped at the next picture.

The snapshot format is unchanged; links missing in older snapshots are found again when they are loaded.
