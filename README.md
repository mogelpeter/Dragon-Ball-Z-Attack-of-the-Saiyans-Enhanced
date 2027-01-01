<div align="center">

# Dragon Ball Z: Attack of the Saiyans Enhanced

**The Nintendo DS game as a native program for Windows, Linux and Steam Deck. Built on your PC, from your own cartridge.**

[![Release](https://img.shields.io/github/v/release/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced?style=flat-square&color=2b6cb0)](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/total?style=flat-square&color=2f855a)](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20Steam%20Deck-4a5568?style=flat-square)](#install)
[![License](https://img.shields.io/badge/license-GPL--3.0--or--later-718096?style=flat-square)](LICENSE)
[![Discord](https://img.shields.io/badge/Discord-join-5865F2?style=flat-square&logo=discord&logoColor=white)](https://discord.gg/Vb48qwrg9B)

### [Download](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest) &nbsp;·&nbsp; [Install](#install) &nbsp;·&nbsp; [Keys](#keys) &nbsp;·&nbsp; [Mods](#mods) &nbsp;·&nbsp; [Share your mod](#share-what-you-made) &nbsp;·&nbsp; [Help](#help)

</div>

---

This is not an emulator: the game's own code is translated to C and compiled for your PC, with a modern window around it. **The game is not included.** You need a `.nds` file made from your own cartridge (Europe or USA).

## What you get

| | |
|---|---|
| **Sharp picture** | 3D at 2x, 4x or 8x and text in a real font, or exactly the DS picture |
| **Your screen** | Stacked, side by side or widescreen, fullscreen |
| **Snapshots** | Save and load at any moment, besides the normal save |
| **Mods** | Super Saiyan, new bosses, harder or easier fights, and an editor for your own |
| **Comfort** | Fast forward, 5 save slots, gamepad, cheats, five languages (European release) |
| **Updates** | The game tells you about a new version and installs it if you want |

## Install

### Windows 10 / 11

1. Download **`release-<version>.zip`** from the [latest release](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases/latest) (not *Source code*).
2. Right-click it, **Extract All...**
3. Double-click **`Install.bat`**, choose your ROM and a folder, click **Install**.

The first time takes 10 to 20 minutes, because the free build tools are installed too (about 6 GB, internet needed). Then press **Play now**.

*"Windows protected your PC"?* Click **More info**, then **Run anyway**.

<details>
<summary><b>Linux and Steam Deck</b></summary>

1. Install [Rust](https://rustup.rs), `clang` or `gcc`, the SDL3 development files, `curl` and `unzip`.
2. Download and extract `release-<version>.zip` as above.
3. In that folder: `./Install.sh "/path/to/your game.nds"`
4. Start `game/dbz`. On a Steam Deck add it as a non-Steam game.

There is no menu bar on Linux, everything is on [keys](docs/GUIDE.md#all-keys).

</details>

<details>
<summary><b>Update, go back, uninstall</b></summary>

- **Update:** answer **Yes** when the game offers it. Save at a save point first. By hand: run the `Install.bat` of the newer release into the same folder. Settings and saves stay.
- **Go back:** every older version is on the [releases page](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/releases).
- **Uninstall:** the *Uninstall* shortcut or *Apps > Installed apps*. It can keep your save.
- Europe and USA games need a folder each.

</details>

## Keys

| DS | Key | | Game | Key |
|---|---|---|---|---|
| D-pad | Arrow keys | | Fast forward | Tab |
| A / B | X / Z | | Take / load a snapshot | F5 / F7 |
| X / Y | S / A | | Mods | Shift+F4 |
| L / R | Q / W | | Cheats | F4 |
| Start / Select | Enter / Right Shift | | Fullscreen | F11 |
| Touch screen | Mouse | | Change keys and gamepad | F1 |

Everything else is in the menu bar. [All keys, snapshots, saves and languages](docs/GUIDE.md)

## Mods

**Shift+F4** turns them on and off. These come with the game:

| Mod | What it does |
|---|---|
| **Super Saiyan** | Goku transforms in a fight: golden hair and aura, and Super Saiyan 2 after that |
| **Majin Buu**, **Dream fights** | New bosses: ask the turtle at Kame House |
| **Hard mode**, **Story mode** | Stronger or weaker enemies |
| **Quick training**, **Generous bosses** | More EXP, AP and zeni |
| **Developer room** | The developers' own test room |

**Make your own:** *Game > Mod editor* opens a graphical editor in your browser. Draw sprites and faces, put people, talks and fights on maps, change dialogue and enemies. Guide: [docs/MODS.md](docs/MODS.md)

## Share what you made

Made something good? It can become part of the game.

1. Press **Shift+F4**, choose your mod, press **S**. That packs it into one `.zip`, without any file of the game.
2. Drop the file in one of these places:
   - **[Discord](https://discord.gg/Vb48qwrg9B)**, in the support channel
   - **[the form on GitHub](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/issues/new?template=share-a-mod.yml)**
3. Say whether it may be added. Your name goes into the credits.

Please share only your own drawings, texts and ideas, never a ROM or a built game.

## Help

- **Something is wrong?** Press **F10**. It makes one file with everything needed to find the problem. Post it on [Discord](https://discord.gg/Vb48qwrg9B) or as an [issue](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/issues/new/choose).
- **What works:** the game runs in both releases, on Windows and Linux. Linux was tested under WSL, not on a real Steam Deck. New playable characters by mods are not possible yet.

| More | |
|---|---|
| [Guide](docs/GUIDE.md) | All keys, snapshots, saves |
| [Mods](docs/MODS.md) | The editor and every file format |
| [Changelog](docs/CHANGELOG.md) | What changed in each version |
| [Roadmap](docs/ROADMAP.md) | What comes next, what is not tested |
| [Building](docs/BUILDING.md) | How it works, building by hand |

## Legal

Code and documentation: [GNU GPL v3 or later](LICENSE), details in [NOTICE](NOTICE). This repository and every release hold source code only: no ROM, no file or picture of the game, no built game. The built game contains the game's own code, so it stays on your PC; please do not upload it. This is an unofficial fan project. *Dragon Ball Z: Attack of the Saiyans* belongs to its owners (Bandai Namco, Toei Animation, Shueisha, Bird Studio, Akira Toriyama), Nintendo DS is a trademark of Nintendo. [Third-party code and more](docs/BUILDING.md#legal-details)

## Credits

- **[sackchief](https://github.com/sackchief)**, whose **[DQIX Enhanced](https://github.com/sackchief/dqix-enhanced)** was the model for this project: recompiling on the player's PC, Enhanced mode, widescreen, HD text and the menus. No code of it is used here. Have a look at it too.
- **[@Davidovariel6](https://github.com/Davidovariel6)** for fixes to the sound and the 3D picture timing ([#1](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/pull/1), [#2](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/pull/2), [#3](https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced/pull/3)).
