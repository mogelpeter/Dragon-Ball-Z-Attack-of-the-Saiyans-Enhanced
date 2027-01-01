# How it works and building by hand

Back to the [README](../README.md). You do not need this to play: `Install.bat` / `Install.sh` do all of it.

## How it works

```
your ROM --ndsx--> arm9.bin, arm7.bin, files --armlift--> C code --clang--> dbz.exe
```

- **`tools/ndsx`** reads your ROM and extracts the two CPU programs, the file system and the title icon.
- **`tools/armlift`** turns every ARM basic block of both CPUs into a C function.
- **`src/core`** is the console around that code: memory bus, interrupts, DMA, 2D engines, 3D geometry engine and rasterizer, 16 channel audio, game card and save memory.
- **`src/app`** is the SDL3 window, menu, settings and input.
- **`tools/dbzpack`** is the mod editor; it also turns the game's pictures, sprites, texts, scripts and tables into files you can edit, and back.

Details and findings: [ANALYSIS.md](ANALYSIS.md).

## Building by hand

```
cargo run --release -p ndsx -- "rom/Dragon Ball Z - Attack of the Saiyans (EU).nds"
scripts\build.bat
build\dbz.exe extracted "rom\Dragon Ball Z - Attack of the Saiyans (EU).nds"
```

Needs Rust (MSVC), the Visual Studio C++ build tools, LLVM (clang) and the SDL3 VC development package (`SDL3_DIR`, or `deps\sdl3`). On Linux: `scripts/build.sh`.

## Repository layout

| Path | What |
|---|---|
| `Install.bat`, `Install.sh`, `Update.bat`, `Update.sh` | Start the installer, rebuild after an update, the in-game updater (Linux) |
| `src/core` | The console around the game's code: CPUs, bus, 2D, 3D, sound, mods |
| `src/app` | Window, menu, settings, panels |
| `tools/` | `ndsx`, `armlift` and `dbzpack` (Rust) |
| `installer/`, `scripts/` | Wizard, updater, uninstaller; build scripts |
| `release/` | Makes a release (source only) |
| `docs/` | [Guide](GUIDE.md), [mods](MODS.md), [changelog](CHANGELOG.md), [roadmap](ROADMAP.md), [work log](HISTORY.md), [HD text](HD-TEXT.md), [analysis](ANALYSIS.md) |

## ROM facts

| | |
|---|---|
| Title / code | `DB KAI RPG` / `BRPP` (EU), maker `AF` |
| ARM9 | file offset 0x4000, entry/load 0x02000800 / 0x02000000, size 0xA3278 |
| ARM7 | file offset 0xA7400, entry/load 0x02380000, size 0x27124 |
| FNT / FAT | 0xCE600 (96879 B) / 0xE6200 (56080 B) |
| ROM size | 128 MiB |

## Legal details

- **Code and documentation** are licensed under the [GNU GPL v3 or later](../LICENSE) (copyleft: forks and redistributions stay open source). What the license does and does not cover, and the third-party code, are in [NOTICE](../NOTICE).
- **No game material is distributed.** The repository and every release contain only source code and documentation: no ROM, no game asset, no extracted file, no icon or picture of the game, no compiled game program. The recompiled game (`dbz.exe`) contains the game's own code, so it is built on *your* PC from *your* cartridge dump by the installer and stays there. Please do not upload a built game or a ROM anywhere.
- *Dragon Ball Z: Attack of the Saiyans* and its characters belong to their owners (Bandai Namco, Toei Animation, Shueisha, Bird Studio, Akira Toriyama); Nintendo DS is a trademark of Nintendo. This is an unofficial fan project, not affiliated with or endorsed by any of them, and it needs a copy of the game that you own.
- **Included third-party code:** [`stb_truetype.h`](https://github.com/nothings/stb) (public domain / MIT) in `src/third_party`. HD text uses a TrueType font that is already on your PC; no font is shipped.
- **Third-party software** is downloaded by the installer from its official place and is not part of this repository: SDL3 ([zlib license](https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt)), the Visual Studio C++ build tools, Rust and LLVM (installed with `winget`). The cheat codes in `src/app/cheats_db.c` (52 codes for this game) are plain Action Replay numbers taken from a community cheat database; nobody needs the database file itself, and it is not part of this repository (`tools/cheatdb/embed.py` is the one-time converter).
- The tools only read data that is not copy protected (they do not decrypt or circumvent anything).
- This is not legal advice. Copyright law differs between countries; check what applies to you before you use the project.
