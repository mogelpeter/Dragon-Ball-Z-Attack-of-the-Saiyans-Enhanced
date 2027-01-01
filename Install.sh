#!/bin/sh
# Linux / Steam Deck installer: builds the game from your own ROM into ./game.   usage: ./Install.sh "/path/to/your game.nds"
# Needs: cargo (rustup), a C compiler (clang or gcc), the SDL3 development files (or SDL3_DIR=<prefix with include/ and lib/>), curl.
set -e
cd "$(dirname "$0")"
ROM=$1
[ -n "$ROM" ] && [ -f "$ROM" ] || { echo "usage: ./Install.sh \"/path/to/Dragon Ball Z - Attack of the Saiyans.nds\""; exit 1; }
command -v cargo >/dev/null || { echo "cargo is missing: install Rust from https://rustup.rs"; exit 1; }
command -v clang >/dev/null || command -v gcc >/dev/null || { echo "no C compiler: install clang or gcc"; exit 1; }
echo "== Reading your ROM"
mkdir -p rom && { [ "$ROM" -ef rom/game.nds ] || cp -f "$ROM" rom/game.nds; }
SUM=$(sha1sum rom/game.nds | cut -d' ' -f1)
case "$SUM" in
  38514326cb14ab397028e80d8c093749940ef5be) echo "   Europe (BRPP), known good dump" ;;
  b5d8ebbc8813db68270ea02f0e581f6005f54736) echo "   USA (BRPE), known good dump" ;;
  *) echo "   This ROM ($SUM) is not one of the dumps the game was tested with: it may still work if it is a BRPP or BRPE ROM." ;;
esac
cargo run --release -p ndsx -- rom/game.nds
echo "== Recompiling the game code"
rm -rf build
sh scripts/build.sh
echo "== Putting the game folder together"
mkdir -p game && rm -rf game/data && cp build/dbz game/dbz && { [ ! -f build/dbzpack ] || rm -f game/dbzpack; cp -f build/dbzpack game/dbzpack; } && cp -r extracted game/data
printf 'version %s\nbuilt %s\nrom sha1 %s\n' "$(cat VERSION 2>/dev/null || echo ?)" "$(date -u +%Y-%m-%d)" "$SUM" > game/version.txt
echo "== Done: run game/dbz (on a Steam Deck: add it as a non-Steam game)"
