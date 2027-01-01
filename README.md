<div align="center">

# Dragon Ball Z: Attack of the Saiyans Enhanced

**The Nintendo DS game as a native program for Windows (and Linux / Steam Deck), built on your PC from your own cartridge dump.**

[![Release](https://img.shields.io/github/v/release/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced?style=flat-square&color=2b6cb0&include_prereleases)](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/total?style=flat-square&color=2f855a)](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-718096?style=flat-square)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20Steam%20Deck-4a5568?style=flat-square)](#install)
[![Written in](https://img.shields.io/badge/written%20in-C%20%2B%20Rust-b7791f?style=flat-square)](#how-it-works)
[![Discord](https://img.shields.io/badge/Discord-join%20the%20server-5865F2?style=flat-square&logo=discord&logoColor=white)](https://discord.gg/Vb48qwrg9B)
[![Discord user](https://img.shields.io/badge/Discord-%40mogelpeter-5865F2?style=flat-square&logo=discord&logoColor=white)](https://discord.gg/Vb48qwrg9B)

[Download](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest) &nbsp;|&nbsp; [Install](#install) &nbsp;|&nbsp; [Playing](#playing) &nbsp;|&nbsp; [Mods](#mods) &nbsp;|&nbsp; [Status](#status) &nbsp;|&nbsp; [How it works](#how-it-works) &nbsp;|&nbsp; [Roadmap](docs/ROADMAP.md)

</div>

---

A static recompilation of *Dragon Ball Z: Attack of the Saiyans* (Europe `BRPP` or USA `BRPE`): the game's own ARM code is translated to C and compiled for your PC, with a modern window around it. It is not an emulator with a ROM inside, and nothing of the game is in this project: the installer builds everything from your own copy.

| | |
|---|---|
| **Sharper picture** | 3D at 2x, 4x or 8x resolution and **HD text**: dialogue, names and labels drawn with a real font. Or *Classic*: exactly the DS picture. |
| **Your screen** | Stacked, side by side or widescreen with a small second screen in a corner, fullscreen, integer scaling. |
| **Snapshots** | Save the whole game at any moment and go back to it. Your save file stays as it is. |
| **Mods** | A new story with the androids and Cell, new bosses, harder or easier fights, a Super Saiyan transformation: several mods come with the game, and you can [make your own](docs/MODS.md). |
| **Cheats** | 52 built-in codes in a list you can search, with a protection that never lets a broken save replace a good one. |
| **Comfort** | Fast forward, faster messages, five save slots, gamepad and keys as you like, language switch while you play (Europe), screenshots. |
| **One-click installer** | `Install.bat` asks for the ROM and a folder, gets the free build tools if they are missing and builds the game. Updates are offered in the game. |

The ROM and everything extracted from it are never part of this repository.

## Install

**What you need:** a Windows 10 or 11 PC (64-bit) with about 6 GB free space and an internet connection, and a `.nds` file made from **your own** *Dragon Ball Z: Attack of the Saiyans* cartridge (Europe or USA). The game is not included and this project cannot give it to you. Nothing of the game is downloaded: the installer builds it on your PC from your ROM.

### Windows

1. Open the **[latest release](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest)** and, under **Assets**, download **`release-<version>.zip`**.
   Use that file, **not** *Source code (zip)* and not the green *Code > Download ZIP* button: those are the raw repository and miss the version stamp and the release checks.
2. Extract it: right-click the zip, **Extract All...**, then open the new folder.
3. Double-click **`Install.bat`**. A setup window opens.
4. Choose your **ROM** (the `.nds` file), the **folder** to install into and the **shortcuts** you want, then click **Install**.
5. Wait. The first install takes **10 to 20 minutes**: it installs the free build tools once (Visual Studio C++ build tools, Rust, LLVM, SDL3) and builds the game from your ROM. Windows may ask for permission to install them: choose **Yes**.
6. Press **Play now**. Later, start the game from the **desktop / Start menu shortcut**.

If Windows says **"Windows protected your PC"** when you start `Install.bat`: click **More info**, then **Run anyway**.

### Linux and Steam Deck

1. Download `release-<version>.zip` from the **[latest release](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest)** the same way and extract it.
2. Install Rust ([rustup.rs](https://rustup.rs)), a C compiler (`clang` or `gcc`) and the SDL3 development files (or set `SDL3_DIR`).
3. In a terminal in the extracted folder: `./Install.sh "/path/to/your game.nds"`. The game ends up in `game/` (run `game/dbz`; on a Steam Deck add it as a non-Steam game).
4. On Linux the window has no menu bar; everything is on keys (F1 controls, F2 layout, F4 cheats, Shift+F4 mods, F5 / F7 take / load a snapshot, Shift+F5 all snapshots, F10 bug report, Ctrl+F5 next language, F6 check for updates, Ctrl+F7 Discord). The update window appears at start as on Windows. Needs `curl` and `unzip` for the update check and the updater.

### Update and uninstall

- **Update, the easy way:** when a new release is out, the game tells you at start (the window title shows your version): *Update available* with **Yes** or **No**. Yes keeps the game running: the new version is downloaded and built from your ROM in the background (a progress strip shows the state), then the game restarts by itself (you confirm only once, at the start, so save at a save point first); saves and settings stay, the old version is kept in `update/previous/<version>`. *Help > Check for updates...* (F6) asks on demand; *Look for updates when the game starts* turns the check off. Windows uses `installer/update.ps1`, Linux `Update.sh`.
- **Update by hand:** download the newer `release-<version>.zip`, extract it and run `Install.bat` again (it keeps your settings and saves), or run `Update.bat` in a git checkout. All older releases stay on the [releases page](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases) if you want to go back.
- **Uninstall:** use the *Uninstall* shortcut or *Apps > Installed apps*. It can keep your save and settings.
- Both game versions work; a USA game and a Europe game each need their own install folder.

## Playing

| Keys | |
|---|---|
| Arrow keys | D-pad |
| X / Z | A / B |
| S / A | X / Y |
| Q / W | L / R |
| Enter / Right Shift | Start / Select |
| Mouse | Touch screen |
| Tab | Fast forward |
| P | Pause |
| F2 / F3 / F9 / F11 | Layout / window size / swap screens / fullscreen |
| F12 | Screenshot |
| F4 | Cheats window |
| Shift+F4 | Mods list ([how to make a mod](docs/MODS.md)) |
| F5 / F7 | Take a snapshot / load it again (save states, see below) |
| Shift+F5 | All snapshots, with a picture of each |
| Ctrl+F5 / F6 / Ctrl+F7 | Next language (EU) / check for updates / join the Discord (also in the Game and Help menus) |
| F10 | Report a bug: makes one `.zip` (picture of both screens, snapshot of the running game, save, settings, facts about the PC) and opens Discord or a GitHub issue to drop it into. Nothing is sent by itself |
| F1 | Controls editor (keyboard and gamepad) |

**Snapshots** (save states, as in melonDS or DeSmuME): F5 puts the game as it is right now, at any moment, into a snapshot, F7 brings it back exactly as it was. *Game > Snapshots > All snapshots...* (Shift+F5) has 8 slots with a picture of each, 3 automatic ones (one every 5 minutes of play, *Automatic snapshot every 5 minutes* turns it off) and *Undo load* (the game as it was before the last load). A snapshot never changes your save file: after loading one you can save at a save point as usual and the save is written over the one you have now, valid. Snapshots belong to the save slot and keep working after an update (from version 0.6.0 on; should a later version have to change their format, older ones are refused, not loaded wrong); they are in `snapshots/` in the game folder.

Everything else is in the menu bar. *Game > Language* switches the European release between English, French, German, Italian and Spanish at once (the USA release is English only). *Help > Join the Discord* opens the invite to message the author. Saves, settings and screenshots are in the game folder (*Game > Open the game folder*). *Game > Export save file...* and *Import save file...* move your progress between PCs or from an emulator.

## Mods

*Game > Mods...* (Shift+F4) turns them on and off. These come with the game, all turned off at first:

| Mod | What it does |
|---|---|
| **Super Saiyan** | Goku can become a Super Saiyan in a fight (golden hair and aura, +130 %), and from there a Super Saiyan 2 (upright hair, lightning, +180 %) |
| **Androids and Cell** | A new story for after the game, in six chapters: talk to Trunks outside Kame House. Androids 17 to 20, all three forms of Cell, the Cell Games, and Gohan as a Super Saiyan 2 |
| **Majin Buu**, **Dream fights** | New bosses: ask the turtle at Kame House |
| **Hard mode**, **Story mode** | Stronger or weaker enemies and bosses |
| **Quick training**, **Generous bosses** | More EXP, AP and zeni |
| **Developer room** | The developers' own test room |

A mod can change pictures, sprites, texts, battle data and scripts, add new files and give the fighters new transformations, even tell a story of its own, mostly with small text files.

**Make your own:** *Game > Mod editor* (or E in the list of mods) opens a graphical editor in your browser. Draw sprites and faces, put people, talks, fights and doors on maps, rewrite the dialogue, change enemies and items. Everything goes into a mod of your own, and the editor runs on your PC only. The guide is **[docs/MODS.md](docs/MODS.md)**.

## Status

| Area | State |
|---|---|
| Fields, dialogue, menus, fights, bosses | Working, Europe and USA |
| Picture, sound, touch, gamepad | Working |
| Saves, snapshots, cheats, mods | Working |
| Installer, updates, uninstaller | Working on Windows; on Linux from the terminal |
| Linux / Steam Deck | Builds and runs (tested under WSL), keys instead of a menu bar |
| New playable characters by mods | Open |

Something looks wrong? **F10** makes one file with everything needed to find it. What was done, how it was checked and what is open is in the **[roadmap](docs/ROADMAP.md)**.

## How it works

```
your ROM --ndsx--> arm9.bin, arm7.bin, files --armlift--> C code --clang--> dbz.exe
```

- **`tools/ndsx`** reads your ROM and extracts the two CPU programs, the file system and the title icon.
- **`tools/armlift`** turns every ARM basic block of both CPUs into a C function.
- **`src/core`** is the console around that code: memory bus, interrupts, DMA, 2D engines, 3D geometry engine and rasterizer, 16 channel audio, game card and save memory.
- **`src/app`** is the SDL3 window, menu, settings and input.
- **`tools/dbzpack`** is the mod editor; it also turns the game's pictures, sprites, texts, scripts and tables into files you can edit, and back.

Details and findings: [docs/ANALYSIS.md](docs/ANALYSIS.md).

## Building by hand

```
cargo run --release -p ndsx -- "rom/Dragon Ball Z - Attack of the Saiyans (EU).nds"
scripts\build.bat
build\dbz.exe extracted "rom\Dragon Ball Z - Attack of the Saiyans (EU).nds"
```

Needs Rust (MSVC), the Visual Studio C++ build tools, LLVM (clang) and the SDL3 VC development package (`SDL3_DIR`, or `deps\sdl3`). `Install.bat` does all of this for you.

## Repository layout

| Path | What |
|---|---|
| `Install.bat`, `Install.sh`, `Update.bat`, `Update.sh` | Start the installer (Windows / Linux), rebuild after an update, the in-game updater (Linux) |
| `src/core`, `src/app` | Runtime and front end |
| `tools/` | `ndsx`, `armlift` and `dbzpack` (Rust) |
| `installer/` | Wizard, build driver, uninstaller |
| `scripts/` | Build scripts for Windows and Linux |
| `docs/` | [How to make mods](docs/MODS.md), [roadmap](docs/ROADMAP.md), [HD text](docs/HD-TEXT.md), [analysis](docs/ANALYSIS.md) |

## ROM facts

| | |
|---|---|
| Title / code | `DB KAI RPG` / `BRPP` (EU), maker `AF` |
| ARM9 | file offset 0x4000, entry/load 0x02000800 / 0x02000000, size 0xA3278 |
| ARM7 | file offset 0xA7400, entry/load 0x02380000, size 0x27124 |
| FNT / FAT | 0xCE600 (96879 B) / 0xE6200 (56080 B) |
| ROM size | 128 MiB |

## Legal

- **Code and documentation** are licensed under the [GNU GPL v3 or later](LICENSE) (copyleft: forks and redistributions stay open source). What the license does and does not cover, and the third-party code, are in [NOTICE](NOTICE).
- **No game material is distributed.** The repository and every release contain only source code and documentation: no ROM, no game asset, no extracted file, no icon or picture of the game, no compiled game program. The recompiled game (`dbz.exe`) contains the game's own code, so it is built on *your* PC from *your* cartridge dump by the installer and stays there. Please do not upload a built game or a ROM anywhere.
- *Dragon Ball Z: Attack of the Saiyans* and its characters belong to their owners (Bandai Namco, Toei Animation, Shueisha, Bird Studio, Akira Toriyama); Nintendo DS is a trademark of Nintendo. This is an unofficial fan project, not affiliated with or endorsed by any of them, and it needs a copy of the game that you own.
- **Included third-party code:** [`stb_truetype.h`](https://github.com/nothings/stb) (public domain / MIT) in `src/third_party`. HD text uses a TrueType font that is already on your PC; no font is shipped.
- **Third-party software** is downloaded by the installer from its official place and is not part of this repository: SDL3 ([zlib license](https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt)), the Visual Studio C++ build tools, Rust and LLVM (installed with `winget`). The cheat codes in `src/app/cheats_db.c` (52 codes for this game) are plain Action Replay numbers taken from a community cheat database; nobody needs the database file itself, and it is not part of this repository (`tools/cheatdb/embed.py` is the one-time converter).
- The tools only read data that is not copy protected (they do not decrypt or circumvent anything).
- This is not legal advice. Copyright law differs between countries; check what applies to you before you use the project.

## Credits

Thanks to **[@Davidovariel6](https://github.com/Davidovariel6)** for contributing fixes: the sound core (the console's volume table, lost notes, ADPCM), the audio output that no longer breaks up, and the 3D picture timing that removes the garbled battle sprite frames ([#1](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/pull/1), [#2](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/pull/2), [#3](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/pull/3)).

Big thanks to **[sackchief](https://github.com/sackchief)** and his **[DQIX Enhanced](https://github.com/sackchief/dqix-enhanced)** project (the Dragon Quest IX recompilation). It was the model this project orients itself on; no code of it is used here, but these ideas and features were taken from it as a guide:

- the whole approach: recompile the game's own ARM code to C and build it on your PC from your own cartridge dump, with a modern window around it;
- **Classic and Enhanced mode** (exact DS picture, or hi-res 3D) and the **widescreen layouts**;
- **HD text**: redrawing the game's letters with a TrueType font at full resolution, and the idea of "labels" for text that is a picture;
- the **cheats menu**, **save slots**, the in-window **update check** and the bug report / Discord entries in the menu.

If you like this project, have a look at his too.
