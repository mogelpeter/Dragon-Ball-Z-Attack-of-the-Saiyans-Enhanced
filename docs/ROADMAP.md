<div align="center">

# Roadmap

**Where DBZ Attack of the Saiyans Enhanced stands and what comes next.**

![Done](https://img.shields.io/badge/done-13-2f855a?style=flat-square)
![In progress](https://img.shields.io/badge/in%20progress-1-b7791f?style=flat-square)
![Planned](https://img.shields.io/badge/planned-0-4a5568?style=flat-square)

*Last updated: 2026-12-10*

</div>

> **Rule:** this file is updated in the same commit as the work it describes. An item moves to **Done** only when it is finished *and* verified (built, run, and tested as far as it can be without a person watching). What was not verified is listed under *Not verified yet*.

## At a glance

| # | Step | State |
|---|------|:-----:|
| 1 | Extract the ROM (ndsx) | ✅ Done |
| 2 | Analyse the game | ✅ Done |
| 3 | Recompile ARM9 + ARM7 to C (armlift) | ✅ Done |
| 4 | Runtime: 2D engines, 3D engine, VRAM, input, touch, saves, divider, audio | ✅ Done (3D extras open) |
| 5 | Application shell: window, menu, settings, installer, uninstaller, icon | ✅ Done |
| 6 | Playing through the game (intro, house, island, save point) | 🔶 In progress |
| 7 | USA ROM support | ✅ Done |
| 8 | Cheats (built in, from a community code list) | ✅ Done |
| 9 | Gamepad + controls editor | ✅ Done |
| 10 | Enhanced mode: hi-res 3D, smooth textures | ✅ Done |
| 10b | HD text (sackchief-style) | ✅ Done for 2D text (3D text open) |
| 11 | Widescreen | ✅ Done (layout) |
| 12 | Save slots, bug report, update window, Discord button, language switch | ✅ Done |
| 13 | Installer polish, Linux / Steam Deck | ✅ Done |

## Done

- **Extract / analyse / lift / runtime.** The real game boots, plays the intro, runs Gohan's house, Master Roshi's briefing and the Kame House island at 60 fps. Notes: [ANALYSIS.md](ANALYSIS.md).
- **Application shell.** Dark SDL3 window with a native dark menu bar (Game / Graphics / View / Help), `settings.ini` + `controls.ini`, layouts (stacked, side by side, swap), window size, integer scaling, fullscreen, pause, fast forward, PNG screenshots, reset.
- **Installer.** `Install.bat` opens a dark wizard (ROM, folder, shortcuts), installs the build tools if missing, builds the game from your ROM, makes shortcuts and an uninstaller. Verified with the mouse-free wizard test: a full install runs through all pages and no console window shows up at any time (`installer/launch-hidden.vbs`); `dbz.exe` is a GUI program (it used to open a console).
- **Save file.** The game's 64 KiB EEPROM is saved every 2 seconds and on exit. *Game > Export save file...* / *Import save file...* (accepts `.sav` and DeSmuME `.dsv`; the old save is kept as `.bak`). Verified: a save point writes the EEPROM, and an imported save makes *Continue* available on the title screen.
- **Icon.** The game's own DS title icon (read from the ROM banner by ndsx) is embedded in `dbz.exe` and used for the window and the shortcuts.
- **Audio.** Music and sound effects play in the window; confirmed by ear (the volume menu, mute and fast forward drop / scale it). Fixed 2026-12-10 (contributed by davidovariel6): the console's stepped volume table (quiet notes were 2 to 16 times too quiet), notes restarted in the same instant were lost, DS-exact ADPCM step; the window keeps a cushion of audio queued (`audio_latency_ms`, 0 = automatic) so it no longer breaks up.
- **3D picture timing** (contributed by davidovariel6). The polygon list is latched at VBlank and drawn at line 215 like the hardware; battle sprites no longer show a garbled frame at animation steps. Verified: same battle frame headless, garbled before, clean after.
- **2D effects.** Master brightness (fades) and alpha / brighten / darken blending.

- **Gamepad and controls editor.** Any SDL3 gamepad works (hot-plug), the left stick acts as the D-pad, defaults follow the DS layout (east = A, south = B). *Game > Controls...* (F1) opens an in-window editor: pick a button, press a key or gamepad button; saved to `controls.ini` (`pad_<button>` lines, older files are upgraded).
- **Cheats.** Own menu *Cheats* after *View* (*Cheat list...* F4, *Turn all cheats off*). The codes are **built into the game** (`src/app/cheats_db.c`, cut out of a community R4 / Action Replay database by `tools/cheatdb/embed.py`; nobody needs a `usrcheat.dat`, none is in the repository or in a release, the drop-a-file update is gone); the list shows folders and codes, Enter toggles, the note of the selected code ("Press Select" ...) is shown word-wrapped above the key help (it used to run out of the window), the enabled set is kept in `cheats.ini`. Action Replay codes run on main RAM after every frame: writes, conditions (they guard everything up to `D0` / `D2`, including the Select / R+Up key conditions), loops (Y+1 passes), offsets and the `D6..DB` load / store codes. The experience and AP multipliers (x2..x128) patch an instruction, which cannot work in recompiled code, so `armlift` emits a shiftable add at those two places (`cheat_shift[]`) and the cheats set the shift. The DS backlight codes are left out (meaningless on a PC); any other code that rewrites program code or hardware is greyed out as not available. **Message speed** (own codes, not in the database): *Faster messages* (three letters per game tick instead of one) and *Instant messages* (no wait after a letter); a hook in the recompiled message parser (`rt_msg_delay`), found by instruction words, so it works for both releases and touches no save data. Verified: letters per frame 1 / 3 / all with the cheats off / faster / instant.
  Verified: 52 codes found; every code was run against a RAM snapshot taken at the first save point and changes exactly its own fields (all 8 party slots, none beyond; items; money); a headless run to the save point with money / item / rage cheats on writes a save that differs from the plain one only in the cheated fields and the checksum (`dev/cheat_save_test.py`, `dev/cheat_dump.c`).
- **Frame rate** is shown in the window title by default again (*View > Show the frame rate*).
- **USA ROM (BRPE).** Both releases are supported: `armlift` reads the ARM9 layout from the NitroSDK module parameters and knows both builds' code limits, the cheat hooks are found by instruction words, the wizard accepts BRPP and BRPE, the front end picks the ROM matching the built game and refuses the other release with a clear message. One game folder per release (run the installer again for the other). Verified: the USA ROM lifts, links and runs the intro, Gohan's house and its dialogue in the headless harness; `dbz.exe` starts with it (`scripts/build.bat` takes `EXTRACTED` / `BUILD` / `BOOT` for a second build).
- **Save slots, bug report, update window, Discord, language.** *Game > Save slot* 1 to 5 (own save file each, `dbz.sav` is slot 1; switching asks and restarts). *Help > Report a bug...* (F10): a folder `bugreports/<time>` with a screenshot, `info.txt` (version, game code, platform, settings, active cheats) and a copy of the save is made and opened, then **GitHub's new-issue form opens filled in** (version / settings in the body, label *bug*; you drag the screenshot in) or you only keep the folder. **Live update window:** the game asks the GitHub releases API in a background thread at start (*Help > Look for updates when the game starts* turns it off; *Check for updates...* / F6 asks at once); a newer release shows a **clickable strip inside the game window** ("Update v... available - Click here to install it", an x hides it; no pop-up; checked by screenshot and by clicking the x). Clicking the strip (the one confirmation) does **not** close the game: `installer/update.ps1 -Mode Stage` (Windows, `Update.sh stage` on Linux; started without a console window) downloads the release, builds it from your ROM in `update/stage` and reports through `update/status.txt` (shown as a progress strip at the bottom of the game window; log in `update/update.log`) while you keep playing; when it is ready the game restarts by itself (the only confirmation is the click on the strip, which says so) and `-Mode Finish` swaps the files in (old source, `dbz.exe` and `SDL3.dll` kept in `update/previous/<old version>`, old files put back if the swap fails; ROM, saves and settings are never touched) and starts the new version. A failed build leaves everything as it was and shows the error. The progress panel is an opaque two-line box (title with percent, the step wrapped, a bar), checked by screenshot. The restart step takes the game folder from the running program (`-GameDir`: `game` when installed, `build` + `extracted` in a development tree; the first version assumed `game` and silently did nothing in a development tree); if the swap fails the old game is started again and the next start shows the error. Verified with a development-tree layout (dialogs clicked by script: build, restart, new version running). (The first updater closed the game and ran in a console that vanished on any error, e.g. when the ROM is not called `game.nds`; fixed: any `.nds` in `rom` works, errors go to the window.) The window title shows the version (`... v0.3.0  [60 fps]`). **Old releases are never deleted** (`make_release.py` only adds; the updater keeps the previous source). *Help > Join the Discord* (F7) opens the invite. **Language** (*Game > Language*, F5 cycles, EU release only): the game keeps its language in one byte of its option block (`0x0209F7E3`, set from the save or in its own Options; found by following the `en/fr/gr/it/sp` path table); our setting (`language` in `settings.ini`) is written there after the start, the menu switches it live, and a change made in the game's own Options is taken over. The firmware owner info is also copied to `0x027FFC80` now (the game's SDK code reads it). Verified: French and German dialogue in the headless harness (`DBZ_LANG=2/3`), the title shows the version, a fake old version (`DBZ_FAKE_VERSION=0.1.0`) opens the *Update available* window by itself, the whole live flow against a throw-away install (dialog clicked by script: background download and build with progress 3 / 15 / 30 / 40 / 100 %, the restart prompt, the swap, the new version running, backup in `update/previous`), the Linux sources compile with gcc. Not verified: the progress strip by eye, the Linux updater (`Update.sh` was only syntax-checked), the GitHub form in a browser, the language switch inside the real window by mouse.
- **Widescreen layout.** *View > Widescreen* (F2 cycles stacked / side by side / widescreen): the big DS screen in the middle of a 16:9 window, the other one small in a corner (4 corners, 25 / 33 / 50 % wide, opacity 100 / 75 / 50 / 25 %), *Dynamic* hides the small screen when the mouse rests. Swap (F9) trades the roles; touch input follows the scaled screen. Verified by screenshot (title screen). Note: this is a layout; the game itself still draws its 4:3 picture, a wider field of view for the 3D scenes is not part of it.
- **Installer polish.** `VERSION` file and a `game/version.txt` stamp (version, build date, ROM SHA-1) shown in *Help > About*; the installer checks the ROM against the two tested dumps (EU / USA SHA-1) and warns about others; `Update.bat` pulls the project (git checkout) and rebuilds the game from `rom\game.nds`.
- **Linux / Steam Deck.** `Install.sh <rom>`, `scripts/build.sh` (clang or gcc, SDL3 from the system or `SDL3_DIR`) and `src/app/menu_stub.c` (no menu bar: keys F1 / F2 / F4 / F10, SDL message boxes, save export / import via files in the game folder, curl for the update check). Verified: the generated code and the front end compile with gcc under WSL and the game runs there (dummy video / audio drivers) and writes its save. Not verified: `Install.sh` end to end (needs cargo there), real display / audio / gamepad on a Steam Deck.
- **Enhanced mode (hi-res 3D).** *Graphics > Enhanced* with 3D resolution 2x / 4x / 8x and *Smooth textures* (bilinear, alpha weighted). The 3D engine rasterizes a second, hi-res frame on 8 parallel bands (a small thread pool, every band sees all polygons in order); the 2D engines still compose at DS resolution, and where the 3D layer is what you see, the hi-res pixel replaces the DS one (corrected by the ratio of the composed to the DS-resolution colour, so fades and blends survive). A separate exact 1x pass keeps the Classic picture bit-identical (verified: top and bottom screens equal at 1x and 4x). Textures are decoded once per frame (cache). Speed in the headless harness on this PC (CPU emulation included): 1x 408 fps, 2x 314, 4x 162, 8x 58 (3D scenes). Verified: the Kame House island frame at 4x shows the same scene as 1x; `dbz.exe` runs with `res3d = 4`.
- **HD text.** *Graphics > HD text*: the game's dialogue, name tags and menu / button labels are drawn again at hi-res (4x, or the 3D resolution) from a system TrueType font, with the game's own spacing; button icons stay as drawn. How: hooks at the entry and end of the game's one glyph routine tag every canvas pixel it sets, the 2D renderer leaves tagged pixels out of the hi-res picture and `stb_truetype` draws the letters. Works for EU and USA. Verified by images (dialogues, labels, icons) and 60 fps in the window. Details: [HD-TEXT.md](HD-TEXT.md).

## In progress

### 6. Play on
- ✅ Intro, Gohan's house (walking, menu), Master Roshi, Kame House island (walking), save point (touch menu, Yes/No) all work in headless route tests (`dev/route.py`).
- ✅ **First battle** reached and won headless with a max-level save (Continue, Gizard Wasteland, Goku vs. two bandits; `dev/max-battle.route`, run with the save cut to 64 KiB; battle menu: `A` alone = Flee, `L` then `A` = Attack). Damage numbers, battle messages and misses render.
- ✅ 3D features the game uses: it sets `DISP3DCNT = 0x3019` (textures, alpha blending, anti-aliasing) and sends no lighting commands, so toon / specular / fog / edge marking are not needed; anti-aliasing is covered by the hi-res Enhanced mode. `BOX_TEST` / `POS_TEST` are unused so far.
- ⬜ 2D window and mosaic effects: sampled 120 frames from the intro to the island, the window is never enabled and the mosaic size is 0, so they are left out until a scene (a battle?) shows them.
- ⬜ The light, stepped (8x8 tile) translucent shapes on the island (top left of the house, a ring beside it): they are not 3D polygons (none covers that area; the 3D polygons there are 8x8 glyph / icon quads of a 256x512 atlas), so they come from a 2D layer and its blending; needs a reference picture (a DS emulator frame) to tell whether they are correct. Dev tools: `DBZ_POLYDUMP=<3D frame>` lists the polygons of a frame, `DBZ_TEXDUMP=1` writes the textures used to `dev/out/tex_*.ppm`.

*Lesson:* the "island ignores input" bug was the test harness silently dropping scripted inputs beyond 512 entries, not the game.

## Planned

### 10b. HD text, the rest
Battle messages (4 bit textures in the 3D layer, tags on texels) and labels that are pictures (a small hash table of label pictures, like `labels.bin` in DQIX): see [HD-TEXT.md](HD-TEXT.md). **Blocked on a way to get into a fight:** the scripted route stops at the save confirmation ("Overwrite this file?") and never reaches a battle, and battle text cannot be tuned or checked without seeing it, so nothing speculative was added. Checked 2026-12-09 with the save screen at 4x: all letters (title, "Kame House", the question, Yes / No) are redrawn; what stays pixel art are the "FILE" and "Lv" logos and the clock digits (pictures, not letters).

## Not verified yet
- HD text in battles: the message bar ("Attaque de Roi brigand améliorée.") is redrawn at HD and checked by image over 70 frames with the window's per-frame bookkeeping (`DBZ_RENDERFROM`); the stray DS pixels next to the blue name are fixed (2026-12-09). Battle texts in the 3D layer (damage numbers, "TOTAL") and the 'missed' tag are still pictures. Also not verified: on Linux (font search paths), and its look compared with a reference (font size / baseline are tuned by eye); the Windows font files are not shipped.
- The 2026-12-10 sound fixes by ear in the window (the build starts and runs with a dummy audio device; the headless audio dump is louder and does not clip).
- `Update.bat`, the SHA-1 check output in the wizard, Linux with a real display and on a Steam Deck.
- USA: playing on to the save point and a USA save (the scripted route is timed for the EU text), the full installer run with a USA ROM, USA cheat codes in the game.
- Export / Import save dialogs (the code behind them is tested; the native dialogs were not opened).
- Cheats in a real fight: **verified 2026-12-09** (max save, same fight, one cheat at a time: XP +2640 plain, x2 +5280, x128 +337920, x4 with AP x16 +10560; AP +120 plain, x8 +960, x128 +15360, x16 +1920; note `dev/out/cheats_boot.ini` keeps cheats between harness runs, delete it first). Still open: that the save before the Radditz fight stays healthy with cheats on (the old report of a corrupted save: the first version ran codes wrongly: after a failed key condition it ran the rest of the code unconditionally, and the per-character load / store codes used wrong addresses; this could not be reproduced headless because the first fight cannot be reached automatically). The Cheats window and the new menu by eye.
- Enhanced mode in the window by eye (the hi-res picture is only verified by dumped images), 8x speed on slower PCs, the extra detail in 3D battles (the island scene is mostly 2D).
- Controls editor drawing and rebinding by eye, and a real gamepad (code builds, `controls.ini` round trip checked), folder picker in the wizard, *Reset* menu item.
- The wizard on a PC without the build tools (winget installs).

## Repository layout
| Path | What |
|---|---|
| `Install.bat`, `Install.sh`, `Update.bat` | Start the installer (Windows / Linux), rebuild after an update |
| `src/core` | Emulation runtime: CPUs, bus, 2D / 3D, audio |
| `src/app` | SDL3 front end: window, menu, settings |
| `tools/ndsx`, `tools/armlift` | Rust tools: ROM extractor, ARM-to-C lifter |
| `installer/` | Wizard, build driver, uninstaller, hidden launcher |
| `scripts/build.bat` | Compiles the game |
| `docs/` | Notes and this roadmap |
| `dev/`, `deps/` | Local only (git-ignored): test harness, routes, scripts, `dev/out` for screenshots |
