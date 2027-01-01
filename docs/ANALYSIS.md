# ROM analysis (EU, BRPP; the USA build BRPE is lifted the same way, see below)

Structural findings only, derived from the user's own dump with `ndsx`. No ROM bytes are stored here.

## Code layout (big simplification for the recomp)
- **No overlays**: overlay tables (ARM9 and ARM7) are empty (offset/size 0). All ARM9 code is in `arm9.bin`.
- ARM9 is **not compressed** (`compressed_static_end` = 0 in the module params, found via the `0x2106C0DE` marker at arm9.bin+0xBBC).
- Static image: 0x02000000–0x0209F7A0 (secure area at start). Static BSS: 0x0209F7A0–0x020DF9E0.
- One **autoload block**: ITCM, dest 0x01FF8000, size 0x3A60, no BSS. Autoload list at arm9.bin+0xA3260 (0x020A3260).
- SDK version word 0x04027538 (NitroSDK 4.x/5.x era), backup lib `[SDK+NINTENDO:BACKUP]`; ARM9 contains libc (strftime, printf float tables) and an `/snd/sound_data.sdat` reference.
- Consequence: recompile ARM9 as one flat 0x02000000 image + ITCM blob; no overlay loader needed.

## Data (7010 files, ~ 100 MB of game data in a 128 MiB ROM)
The game uses a custom engine (Dimps-style). Formats are mostly proprietary with 4-byte magics:

| Ext | Count | Magic / note |
|---|---|---|
| `.sb` | 3599 | `SB  ` script bytecode (offset table at 0x08); under `script/` incl. languages `EN/FR/GR` x `cf, cf0, cf1` |
| `.map` | 500 | `dMAP` field/battle maps (largest: 42 MB) |
| `.chr` | 470 | `dCHR` character/enemy models or sprites |
| `.evd` / `.esd` / `.esp` | 1074 / 893 / 181 | event data (`ESD` magic; `.evd` contains `EVD` after a short header) |
| `.img` / `.imp` | 119 / 36 | `dIMG` / `dIMP` images (palette + tiles); `imp` looks compressed |
| `.ima` | 59 | battle cutscene image/anim packs (count + offset table) |
| `.bst` | 57 | `dBST` bust-up portraits |
| `.a` | 7 | icon archives (offset table, 64 KiB) |
| `.zea` | 1 | `azEF` effect pack (`etc/pe.zea`, 4.6 MB) |
| `bdat.bin` | per language | battle database: 35 `BDAT` tables (see below) |
| `.fnt` | 2 | `latin0/1.fnt` font tables |
| `.sdat` | 1 | standard Nitro SDAT (`snd/sound_data.sdat`, 10.9 MB): SYMB 0x40, INFO 0x213D, FAT 0x2180, FILE 0xB6C |

Top-level dirs: `btl` (battle), `ef` (effects), `etc`, `fld` (field/world), `menu`, `script`, `snd`.

## Open questions / next steps
1. Disassemble ARM9 (capstone): find function boundaries, ARM vs Thumb, vtables, jump tables. Identify SDK functions (FS/OS/GX/SND) by signature to map them to host implementations.
2. Reverse the file loader (`FS_` path reads) to see which formats the code decodes and where decompression lives (`dIMP`/`dMAP`/`dCHR` look LZ-style).
3. Decode `SB` bytecode (header: version 1, count, offsets) and `dIMG` to get first rendered assets for the runtime.
4. Check whether `.evd`/`.esd` pairs are event timelines referenced by `SB`.

## ARM9 function map (addresses in the 0x02000000 image; tools: `tools/analysis/xrefs.py`, `dis.py`, need `pip install capstone`)
Usage: `python -I tools/analysis/xrefs.py extracted/arm9.bin "bdat" ".sb"` / `python -I tools/analysis/dis.py extracted/arm9.bin 0x2013054 40`.
- 1528 ARM `push {..,lr}` function starts in the static image (Thumb not surveyed yet; the engine code looks pure ARM so far).
- `0x020033CC` printf-style formatter (`sprintf(buf, fmt, ...)`), used to build paths like `btl/bdat/%s/bdat.bin`.
- `0x0200819C` `load_file(path, dest, size, flags)`: opens via `0x02007ED8` into a 0x5C-byte file object (type 1 = ROM/FS file, 3 = memory), reads via `0x020080B0`. Wrappers: `0x020082C0` (load whole file, e.g. dest 0x02200000, size -1) and `0x020082D0`.
  This is the single choke point for asset I/O, so the recomp can replace it with a host file loader instead of emulating the cart/FS hardware.
- `0x02013054` / `0x02019EC8` load `btl/bdat/<lang>/bdat.bin`; `0x0200B7A8` initialises SDAT sound (`/snd/sound_data.sdat`); `0x02009A94` loads `latin0.fnt`/`latin1.fnt`; `0x020381B4`/`0x02038278`/`0x0204B574` load `.sb` scripts.
- A large data table at ~0x0209B000–0x0209E000 lists asset paths (battle maps, combo scripts, character models).
- Main memory buffer at 0x02200000 is used as the big asset staging area.

## Next
Find the decompressor(s) used for `dIMP`/`dMAP`/`dCHR` (look for LZ-style loops near the loaders), the `SB` bytecode interpreter (dispatch table), and the main loop / VBlank handler (entry 0x02000800).

## dIMP format (decoded, verified on all 36 files)
Header: `dIMP`, byte4 = mode (0: size units of 2 px, 1: units of 8 px), byte5 = palette-size index into the halfword table at 0x02092D7C (`256,32,4,16,256,0,8,0`), byte6/7 = width/height in those units. Then the palette (RGB555 LE), then the packed 8bpp indexed image of W*H bytes (e.g. 256x192 full screen).
Decompressor = `0x0200A6C0` (LZ-style, 256-entry offset table built from three small tables in ARM9, ported in `tools/analysis/imp.py`):
- first byte literal; then control byte `c`:
  `c<0x10` copy `c+1` literals; `0x10` repeat previous byte `next+3` times; `0x11..0x1F` no-op;
  `0x20..0x7F` copy `(c>>4)+1` bytes from `table[c&15]` (relative to the output position); `>=0x80` copy `(c&15)+3` bytes from `table[next_byte]`, then `(c>>4)&7` literals.
- `table[0..31]` are fixed offsets (-1..-16, -18..-48 step 2); `table[i>=32] = t2[i>>5]*width + t1[i&31]` (2-D neighbour offsets, hence width is an input), then 14 entries are swapped with a permutation list. Tables are read from the user's arm9.bin at runtime of the tool.
- dIMP with 32 colours (4 files: `btl/res/win|lose|run.imp`, `menu/icon/menu_en.imp`): the pixels use entries 224..255 for the
  file's own colours (e.g. `lose.imp` has 8 non-zero colours and uses exactly 224..231) and some lower entries of the game's shared palette.
- Packing (tools/dbzpack): any stream of these commands decodes; a greedy packer (longest copy over all 256 table offsets, runs, literals,
  up to 7 literals after a long copy) is within 0.1 % of the game's sizes over all 36 dIMP + 500 dMAP and the game reads it identically.
  dMAP: u32 @+8 is the end of the stream rounded up to 2 bytes; the data after it is kept.
- Loader: `0x02012C50(path, flags, buf)` checks the magic word `0x504D4964` and calls `0x0200A944`; non-dIMP data goes through `0x02083210` (probably dIMG/raw path).

## dIMG format (verified on all 119 files)
Header `dIMG`, byte5 = mode, byte6/7 = w/h units. Mode 0 (118 files): RGB555 palette of 256 entries at +8, then raw 8bpp pixels, size (2w x 2h) – file size matches exactly for all. Mode 3 (`etc/buttons.img`): 16-colour palette, raw 4bpp linear (low nibble first), size (4w x 2h). Images are mostly sprite/UI atlases; the engine's sprite tables (e.g. 0x02092F58 for buttons: offset/attr pairs) cut frames out of them.

## dMAP format (verified: all 500 files decode, size field matches)
`dMAP`, +6/+7 = width/height in 8 px units (battle maps 512x384, field maps up to ~600 px), u32 @+8 = end offset of the packed image (off by 0/1), u32 @+12 = size of an extra header (0 for battle maps, 16/32/48 for field maps; contents unknown) located at +16, then a 256-colour RGB555 palette, then the same packed 8bpp stream as dIMP (`imp.unpack`, width = pixel width). They are pre-rendered background pictures, not tile maps, which makes a high-resolution/widescreen port easier (scrolling backdrops).
After the image comes a second one, packed the same way and of the same size (battle maps have it too): what the ground is like. Every 2 x 2 pixels are one place, and the low halves of its four bytes hold: top left what hurts, top right where one can walk, bottom right shadow (its lowest bit: steps are seen), one bit per height (8 = height 0 ... 1 = height 3; at height 3 only energy balls fly), bottom left the second area of enemies (8). The high half of every pixel says what lies before figures: 128 only before those at height 0, 64 up to height 1, 32 up to 2, 16 before all. `dbzpack edit` reads and writes it. The extra header (57 maps) is a list of blocks `u16 kind, u16 size` with entries of 4 bytes (x 12 bits, y 10 bits, height 2 bits, radius), ended by kind 0; it is kept as it is.

`python -I tools/analysis/assets.py extracted/arm9.bin extracted/data extracted/png` converts all 655 dIMG/dIMP/dMAP files to PNG (local only, `extracted/` is git-ignored).

## SB scripts: header and string table
`SB  `, u16 version 1, u16 1, then six u32 section offsets at +8 (+0x20..+0x3F zero); code starts at 0x40 (section 0). Section 2 is the
string table in all 3599 scripts: `u32 8`, `u32 count`, `u32 offsets[count]` (relative to the end of the list), then 0-terminated strings.
The code names strings by their number (dialogue, speaker names, place names, script / function names, scene ids). Text is Windows-1252
with tags `<p>` (box), `<n>` (line), `<k>` (key), `<c=#rrggbb>` / `<c>`, `<w=N>`, `<d>`. 2757 strings per language are Japanese developer
notes / debug texts (Shift-JIS; identical in every language, recognisable by a kana lead byte 0x82 / 0x83). The game finds the table through
the header offset only: a table moved to the end of the file (offset changed, old bytes left) works (checked in the intro).
The intro narration is `script/EN/cf1/c00/c0001_99.sb` string 9; the house scene after it `cf1/c00/c0001_00.sb`.

## bdat.bin: the battle database
`btl/bdat/<lang>/bdat.bin` (EN FR GR IT SP US JP; loaded whole by `0x02013054` / `0x02019EC8` to the fixed buffer `0x02200000` and used
in place; the next fixed buffer is `0x02220000`, so 128 KiB at most; the largest original, JP, is 120404 bytes). File: `u32 count` (35),
`u32 file size`, `u32 offset[count]`, tables padded to 16 bytes. Table: `BDAT`, u16 0, u16 +6 start of the names, +8 record size, +10
start of the records, +12 record count, +14 hash table (field names), +16 hash buckets (64); field descriptors from +0x20 up to the
names, 4 bytes each: u8 1, u8 type, u16 offset in the record. Names: the table's name (0-terminated), then per field `u16 descriptor
offset, u16 hash link, name` (0-terminated, padded to an even offset). Types: 0 none (a name the code looks up, e.g. `name` / `help`
next to `name_id` / `help_id`), 1 u8, 2 u16, 3 u32, 4 s8, 5 s16, 6 s32, 7 string (u16 offset from the table's start into a pool of
0-terminated strings after the records). Records are packed (fields unaligned). The code finds a table by name (`0x0202A7F8`, strcmp
over the list) and checks the row number against the count at +12. Rebuilding records + pool (strings in row / field order) gives
every original file byte-equal; `dbzpack bdat` / `bdat-pack` use that. Tables: `enemy_param` (173), `boss_param` (55), `Use_Item`,
`Btl_Acc`, `Pt_Eqp`, `Key_Item`, `player_param` (8), `skill_combo`, `skill_<fighter>` / `passive_<fighter>` (goku gohan pikkoro
kuririn tenshin yamcha), text tables `btl_mes_SYS/ITM/BLAST/TUT`, `cf_mes_TUT/MENU/QUEST/LOC/SHOP/COMBO`, `character_name` (237),
`use_item_mes`, `btl_acc_mes`, `pt_eqp_mes`, `key_item_mes`. Enemy names: `name_id` -> row of `character_name` (Bandit King = 37).

## dCHR format
`dCHR`, +4 = version (2; 37 files have 0 and no animations), +5 = palette count n, +6 u16 = tile count t. Then n x 16-colour RGB555 palettes (32 B each) at +8, then t 8x8 4bpp tiles (32 B each, low nibble = left pixel), then the animations: u16 count, u16 0, `u16 offsets[count]` (from after the first 4 bytes); per animation frames up to a 0 byte. A frame: u8 parts, u8 time, parts x (s8 x, s8 y, u8 tile, u8 attr: bit 0 = tile + 256, bit 1 translucent, bits 2-3 shape, bit 4 / 5 flip x / y, bits 6-7 size), u8 marks, marks x 3 bytes (number and signs, x, y), padded to 2. A frame starting with 16 is the wide form: u16 time, u8 parts, parts x 3 u16 (y 10 bits, 0x400 translucent, shape in 14-15; x 12 bits, 0x1000 / 0x2000 flips, size in 14-15; tile). Verified: 429 of 433 files written back byte-equal, the other 4 differ only in unused gaps.

## dBST, .ima, .a
`dBST` (faces): u16 count, then u16 number, u16 place / 512, u16 size / 512 each; a picture: s8 x, s8 y, u8 width, u8 height, u16 colours, the colours from 1 on (RGB555), the packed pixels (the dIMP stream). `.ima` (dIMP pictures) and `.a` (dCHR sprites): u32 size of the list without its last word, then the end of every entry; entries start at multiples of 64 bytes. The layouts of dCHR frames and dBST were learned from the Tinke plugin "DB KAI RPG".

Note for the project: because the recomp lifts the game's own ARM9 code, the original parsers keep working; asset-format work is only needed for enhancements (HD backgrounds, replacing sprites), not for basic function.

## Code discovery results (`tools/analysis/cfg.py`, recursive descent from entry + 1528 push-lr starts)
- Reachable: **113,187 ARM instructions vs only 57 Thumb** (6 Thumb entry points: 0x0200054A, 0x020006E6, 0x0207EBEC, 0x0207EFA8, 0x0207EFC8, 0x0207EFE4 = startup/SDK glue). Covers ~0x6E8FE of the 0x9F7A0 static image; the rest is data/literal pools. **The lifter can be ARM-first; Thumb is a small side job.**
- Indirect transfers: 95 `blx reg` (function pointers/vtables), 108 `bx reg`, ~131 `add<cc> pc,pc,..` (switch tables), a handful of `pop {..pc}`/`add pc`. These need a runtime dispatch (`call_indirect(addr)` -> generated function table) plus switch-table recovery.
- SWI use is negligible (numbers 3, 11 and one 0x123456 semihost-style): BIOS calls are few (Div, CpuSet-like); implement as host helpers.
- CP15/MCR/MRC and MSR/MRS appear ~100 times (cache/TCM/mode setup): treat as no-ops/emulated registers in the runtime.
- Heavy use of `smull` (528, fixed-point math), `clz`, `smulbb`: ARMv5TE DSP multiplies must be lifted exactly.

## armlift (ARM9 lifter) status
- `tools/armlift` (Rust) discovers code (entry, push-lr starts, branch targets, switch-table branch runs, data pointers) and emits one C function per basic block: 139,716 instructions, 21,383 blocks, 0 undecodable words, ~18 MB of C in `build/gen` (git-ignored). Runtime ABI in `runtime/arm_rt.h`.
- `tests/difftest.py` compares lifted code against Unicorn (ARM926) on random words/states: ~19k instructions across seeds, no real mismatch. Deliberately excluded: coprocessor/SWI/MRS/MSR, S-bit exception returns, pc used as operand with register shifts or as multiply operand, unaligned accesses (Unicorn behaves like ARMv6; the ARM9 rotates loads / aligns stores, which is what the lifter does), LDM/STM user-bank forms. `str pc` stores address+8 (ARMv5).
- Next: runtime (bus/memory map, CP15/IRQ/SWI stubs, dispatcher, Thumb entries), then boot the entry point under a host harness and check progress headless.

## Boot status (runtime/, `build_runtime.bat`, run `build\boot.exe extracted\arm9.bin <max_blocks>` with `DBZ_ROM=rom\<file>.nds`)
The lifted ARM9 boots through crt0, SDK OS/PXI init, FS init (reads FNT/FAT from the cartridge through an emulated game-card interface), sound init and into the game's main loop (VBlank IRQs delivered, VRAM/palette/OAM get written, DISPCNT enables BG0-3+OBJ on both screens). What was needed on the host side:
- memory map (ITCM/DTCM/main RAM/shared WRAM/IO/palette/VRAM/OAM), CP15 (DTCM base), banked registers + user-bank LDM/STM, BIOS SWI subset (WaitByLoop, Halt, IntrWait, Div, CpuSet/FastSet), IRQ entry/return like the BIOS stub (handler pointer at DTCM+0x3FFC), immediate DMA and card DMA.
- cartridge header copy at 0x027FFE00 (the SDK's FS reads FNT/FAT offsets there), game-card command interface (0xB7 reads, chip id) backed by the ROM file.
- 6 tiny Thumb functions are run by a minimal Thumb interpreter instead of being lifted.
- jumps into the middle of lifted blocks (computed gotos, unrolled libgcc division, function pointers) work through per-block entry labels (`Cpu.pc_in`).
- ARM7 services are faked on the host for now: PXI "ready" bitmaps in shared RAM, IPCSYNC counter, touch panel replies (tag 6: data bit24 = reply, bits 8-14 = command), sound command counter (tag 7), echo for everything else. FS (tag 11) still loops: the ARM7 side is needed.
- PXI tags seen: 5 RTC?, 6 touch, 7 sound, 8 ?, 11 FS, 12 OS, 13/14 card/ctrdg. The ARM9 callbacks are registered via 0x020854C0 (`PXI_SetFifoRecvCallback`).

## Decision: lift the ARM7 binary too
`arm7.bin` (0x27124 bytes, entry/load 0x02380000) is **pure ARM: 32,678 reachable ARM instructions, no Thumb, no SWI, 113 indirect jumps**. Running the game's own ARM7 code gives the real PXI protocols (touch, sound command queue + SDAT sequencer, RTC, FS, power) for free; we then only emulate ARM7 hardware (SPI touch/firmware/power chip, RTC, 16 sound channels + mixer, timers, IPC FIFO between both CPUs). Plan: generalize armlift (input, base, size, entry, function-name prefix), second Cpu instance + bus, interleave time slices.

## Milestone 2026-12-09: the lifted game boots and renders (both CPUs)
`build_runtime.bat` lifts **ARM9 and ARM7** (`armlift arm9|arm7`), builds `build\boot.exe`; run `set DBZ_ROM=rom\<file>.nds` then `build\boot.exe extracted <frames>`. After ~600 frames the real game shows the Bandai and Monolith Soft logos on both screens (`build/shot_top.ppm`, `shot_bottom.ppm`, rendered by the debug software renderer `runtime/render.c`).
What it took beyond the earlier ARM9-only boot:
- Both CPUs run interleaved (50 ARM9 / 25 ARM7 blocks per slice, 16 slices per scanline); real IPC sync/FIFO between them; timers, DMA (immediate/VBlank/card), VBlank/HBlank/VCount IRQs, `WaitByLoop` consumes simulated time (the SDK IPCSYNC handshake depends on it).
- ARM7 side: memory map (shared WRAM follows WRAMCNT, power-on 3), SPI bus with firmware flash (user settings + CRC), touch controller, power chip, bit-banged RTC, BIOS calls (GetCRC16, Halt, IntrWait...).
- Game card owned via EXMEMCNT bit 11, normal-mode reads below 0x8000 are redirected to 0x8000+(addr&0x1FF), chip-id command B8.
- **Backup memory**: the game checks its save at boot ("Memory reset failed..." screen otherwise). It is a 64 KiB EEPROM with 16-bit addressing on the card's AUXSPI bus; implemented in `machine.c` (`DBZ_SAVE=path` persists it).
- Discovery fixes in armlift: `mov lr, pc` / `ldr lr, =x` / `add lr, pc, #n` return points, code after computed jumps (unrolled libgcc division), jump tables, pointer scan to fixpoint, ARM9 code limited to < 0x02093000, ARM7 regions (crt0, WRAM 0x037F8000 block, main-RAM block 0x027E0000).
- Debug helpers (env vars): `DBZ_BREAK9/7=<hexpc>`, `DBZ_WATCH=<hexaddr>` (ARM9 read watchpoint), `DBZ_FIND=<string>` (search main RAM), `DBZ_FINDV=<hexbytes>` (search VRAM/palette), `DBZ_LAYERS=<hex mask>`, `DBZ_SHOT=<prefix>`.
Not yet: 3D geometry engine, window/blend/mosaic effects, ext-palette corner cases, audio output (ARM7 sound registers are stored only), input, a real window/frame pacing.

## Milestone 2026-12-09 (2): SDL3 window, input, title menu
- `runtime/front.c` (`build\dbz.exe`): SDL3 window (256x384 logical, letterboxed), keyboard -> KEYINPUT/EXTKEYIN (read by both CPUs), mouse -> touch (SPI touch controller + EXTKEYIN pen bit), pacing to 59.83 Hz, Tab = fast forward, F12 = screenshot, window title shows fps (`DBZ_PROF=1` prints emu/render ms per frame). Save file defaults to `saves/dbz.sav`.
- Renderer perf: `getenv` calls inside the per-pixel loops cost ~95 ms/frame; env vars are now read once (render ~1.8 ms/frame, emulation ~0.3 ms/frame).
- ARM7 BIOS calls 0x1A/0x1B/0x1C (GetSine/Pitch/VolumeTable) are served from regenerated tables at BIOS addresses 0x1000-0x1AD4 (no BIOS image; the volume table is an approximation, matters once audio is emulated). The sound engine needs them right after the logos.
- Result: the real game now reaches the title menu ("New Game" / "Continue") on the bottom screen after ~1500 frames. The top screen stays empty (3D layer not implemented yet).

## Milestone 2026-12-09 (3): 3D engine, VRAM banks, hardware divider
- `runtime/gx.c`: GXFIFO command processor (packed commands + direct ports 0x04000440+, DMA timing 7 runs at once because the FIFO never fills), matrix stacks (OpenGL column layout, projection/position/vector/texture), vertex formats (VTX_16/10/XY/XZ/YZ/DIFF), diffuse+ambient+emission lighting, texture matrix, all texture formats (A3I5, 4/16/256 colours, 4x4 compressed, A5I3, direct), near/far/w clipping, perspective-correct software rasterizer with depth test, translucency (opaque pass first) and decal/modulation. The frame is rendered when SWAP_BUFFERS is pending at VBlank and composited as BG0 of engine A (`draw_3d` in render.c). GXSTAT read emulated (FIFO always empty), GXFIFO IRQ raised at VBlank when enabled. Not yet: toon/highlight/shadow, specular, edge marking, fog, anti-aliasing, alpha test reference, rear-plane bitmap, polygon ids, clear-image, BOX_TEST/POS_TEST/VEC_TEST results.
- **VRAM banks are real now** (`arm9.c`): banks A-I live in LCDC layout (`vram[0xA4000]`) and are mapped into BG/OBJ regions per VRAMCNT (`vram_ptr`); `rt_video_state` builds a per-region view for the 2D renderer; textures and ext palettes read the raw banks. The old flat model aliased LCDC bank A with engine A BG VRAM, so a texture bank was drawn as tiles over the 3D layer.
- **Hardware divider/sqrt** (0x280-0x2BF) are emulated (results computed on read). The game builds its projection matrix with them: without it the matrix was all zero and every vertex collapsed to the origin.
- `DBZ_INPUT="frame:hexmask:frames,..."` and `DBZ_TOUCH="frame:x:y:frames,..."` script input for `boot.exe` (mask: KEYINPUT bits 0-9, bit 10/11 = X/Y; A = 1, Start = 8). `DBZ_GXDBG=1` prints GX state every 100 frames, `DBZ_REGS=1` the engine registers at the end.
- Result: title screen renders on both screens (3D logo + sky on top, 2D menu below); pressing A on "New Game" starts the intro (Shenron, typed text, capsule screen with the Ffwd hint).


## USA release (BRPE)
Same game, different build: ARM7 is byte-identical, ARM9 is 0x140 bytes larger (static image 0x9F8E0 instead of 0x9F7A0; the code is re-laid-out, so every address differs). `armlift` reads the static size and the ITCM autoload block from the NitroSDK module parameters (the `21 06 C0 DE` magic near the end of arm9.bin) instead of fixed numbers, and knows the code/data limit of both builds (EU 0x02093000, USA 0x02092FDC, found by aligning the two binaries). The cheat hooks (experience / AP gain) are found by their instruction words, not by address. The runtime needs nothing region specific. A game folder is built from one ROM; the front end refuses a ROM of the other release.
