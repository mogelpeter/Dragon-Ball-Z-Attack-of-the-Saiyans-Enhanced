<div align="center">

# Roadmap

**Where DBZ Attack of the Saiyans Enhanced stands and what comes next.**

![Done](https://img.shields.io/badge/done-18-2f855a?style=flat-square)
![In progress](https://img.shields.io/badge/in%20progress-1-b7791f?style=flat-square)
![Planned](https://img.shields.io/badge/planned-0-4a5568?style=flat-square)

*Last updated: 2027-01-01*

</div>

> **Rule:** this file is updated in the same commit as the work it describes, the details go into the [work log](HISTORY.md). An item is **done** only when it is finished *and* verified (built, run, and tested as far as it can be without a person watching). What was not verified is listed under *Not verified yet*.

## At a glance

| # | Step | State |
|---|------|:-----:|
| 1 | Extract the ROM (ndsx) | ✅ Done |
| 2 | Analyse the game | ✅ Done |
| 3 | Recompile ARM9 + ARM7 to C (armlift) | ✅ Done |
| 4 | Runtime: 2D engines, 3D engine, VRAM, input, touch, saves, divider, audio | ✅ Done (3D extras open) |
| 5 | Application shell: window, menu, settings, installer, uninstaller, icon | ✅ Done |
| 6 | Fights, bosses, mosaic and the other picture effects, repeatable test runs | ✅ Done |
| 7 | USA ROM support | ✅ Done |
| 8 | Cheats (built in, from a community code list) | ✅ Done |
| 9 | Gamepad + controls editor | ✅ Done |
| 10 | Enhanced mode: hi-res 3D (smooth textures switched off) | ✅ Done |
| 10b | HD text (sackchief-style) | ✅ Done (2D text, picture labels, "Victory!!"; numbers stay original) |
| 11 | Widescreen | ✅ Done (layout) |
| 12 | Save slots, bug report, update window, Discord button, language switch | ✅ Done |
| 13 | Installer polish, Linux / Steam Deck | ✅ Done |
| 13b | Save protection for cheats, in-window panels (cheats, controls, save backups) | ✅ Done |
| 14 | Testbench: a private test bench for the game (learned from the DQIX one) | ✅ Done |
| 15 | Mods: add new content to the game (extend it, new characters, ...) | 🔶 In progress (files, new files, tables, texts, scripts, sprites and their frames, transformations, a graphical editor, sharing done; new playable characters open) |
| 16 | Snapshot system (save / load the whole game at any moment) | ✅ Done |

Details of everything done: [work log](HISTORY.md). Per version: [changelog](CHANGELOG.md).

## In progress

### 15. Mods: new content for the game (rest)
Done: everything in [MODS.md](MODS.md): whole and new files, tables, texts, scripts, pictures, sprites with their frames, faces. Open: **new playable characters** (the program knows its six fighters by number: hooks in the recompiled code), a tool for the sounds, new frames in the editor. Mods never write into the save file directly; content a mod adds must leave a save loadable without the mod.

## Not verified yet
- The mod editor on Linux and in other browsers than Chrome. On Linux an update from 0.8.0 inside the game does not bring the editor yet (the old update script runs): run `Install.sh` once.
- Faster drawing on Linux (the helper threads there are new) and on a real handheld.
- Panels: gamepad and mouse by hand; restoring a backup from the list (the import behind it is tested, the restart was not clicked); the refused-save message in the window (the refusal itself is tested headless); `ui.c` on Linux.
- HD text in battles: the message bar ("Attaque de Roi brigand améliorée.") is redrawn at HD and checked by image over 70 frames with the window's per-frame bookkeeping (`DBZ_RENDERFROM`); the stray DS pixels next to the blue name are fixed (2026-12-09). The damage numbers, the "TOTAL" count and all picture digits (HP / KI / LV, result screen) stay original on purpose; the 'missed' tag and the word "TOTAL" are still pictures. Also not verified: on Linux (font search paths), and its look compared with a reference (font size / baseline are tuned by eye); the Windows font files are not shipped.
- The 2026-12-10 sound fixes by ear in the window (the build starts and runs with a dummy audio device; the headless audio dump is louder and does not clip).
- `Update.bat`, the SHA-1 check output in the wizard, Linux with a real display and on a Steam Deck.
- USA: the full installer run with a USA ROM, USA cheat codes in the game.
- The light, stepped see-through shapes on the island (top left of the house, a ring beside it): whether they look the same on a DS.
- Export / Import save dialogs (the code behind them is tested; the native dialogs were not opened).
- Cheats in a real fight: **verified 2026-12-09** (max save, same fight, one cheat at a time: XP +2640 plain, x2 +5280, x128 +337920, x4 with AP x16 +10560; AP +120 plain, x8 +960, x128 +15360, x16 +1920; note `dev/out/cheats_boot.ini` keeps cheats between harness runs, delete it first). Still open: that the save before the Radditz fight stays healthy with cheats on (the old report of a corrupted save: the first version ran codes wrongly: after a failed key condition it ran the rest of the code unconditionally, and the per-character load / store codes used wrong addresses; this could not be reproduced headless because the first fight cannot be reached automatically). The Cheats window and the new menu by eye.
- Enhanced mode in the window by eye (the hi-res picture is only verified by dumped images), 8x speed on slower PCs, the extra detail in 3D battles (the island scene is mostly 2D).
- Controls editor drawing and rebinding by eye, and a real gamepad (code builds, `controls.ini` round trip checked), folder picker in the wizard, *Reset* menu item.
- The wizard on a PC without the build tools (the real installs by winget and by the makers' installers), on ARM64 and on Windows 10; the new setup on Linux.
