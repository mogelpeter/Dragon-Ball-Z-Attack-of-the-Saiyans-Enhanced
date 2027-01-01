#!/bin/sh
# Linux / Steam Deck build: lifts arm9.bin and arm7.bin to C and builds build/dbz. Needs cargo, a C compiler (clang or gcc) and the SDL3 development files.
# EXTRACTED / BUILD choose the folders (default extracted, build); SDL3_DIR may point to a prefix with include/ and lib/ (otherwise pkg-config / system paths are used).
set -e
cd "$(dirname "$0")/.."
EXTRACTED=${EXTRACTED:-extracted}; BUILD=${BUILD:-build}; CC=${CC:-$(command -v clang || command -v gcc)}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
if [ -z "$SKIP_LIFT" ]; then      # SKIP_LIFT=1: reuse $BUILD/gen and gen7 made elsewhere (for testing without cargo)
  cargo build --release -p armlift -p dbzpack
  [ -f "$EXTRACTED/arm9.bin" ] || { echo "run ndsx first"; exit 1; }
  target/release/armlift arm9 "$EXTRACTED/arm9.bin" "$BUILD/gen"
  target/release/armlift arm7 "$EXTRACTED/arm7.bin" "$BUILD/gen7"
  cp -f target/release/dbzpack "$BUILD/dbzpack"    # the picture tool for mods (docs/MODS.md)
fi
mkdir -p "$BUILD/obj9" "$BUILD/obj7" "$BUILD/objc" "$BUILD/objf"
R=$(pwd)
if [ -n "$SDL3_DIR" ]; then SDLI="-I$SDL3_DIR/include"; SDLL="-L$SDL3_DIR/lib -Wl,-rpath,$SDL3_DIR/lib"; else SDLI=$(pkg-config --cflags sdl3 2>/dev/null || true); SDLL=$(pkg-config --libs sdl3 2>/dev/null || echo -lSDL3); fi
OPT="-O1 -w"
for f in "$BUILD"/gen/*.c; do echo "$f"; done | xargs -P "$JOBS" -I{} sh -c "$CC $OPT -c -I'$R/src/core' -I'$R/$BUILD/gen' '{}' -o '$R/$BUILD/obj9/'\$(basename '{}' .c).o"
$CC $OPT -c -I"$R/src/core" -I"$R/$BUILD/gen" src/core/arm9.c -o "$BUILD/obj9/arm9_rt.o"
for f in "$BUILD"/gen7/*.c; do echo "$f"; done | xargs -P "$JOBS" -I{} sh -c "$CC $OPT -DCPU7 -c -I'$R/src/core' -I'$R/$BUILD/gen7' '{}' -o '$R/$BUILD/obj7/'\$(basename '{}' .c).o"
$CC $OPT -DCPU7 -c -I"$R/src/core" -I"$R/$BUILD/gen7" src/core/arm7.c -o "$BUILD/obj7/arm7_rt.o"
for f in cpu machine render gx audio text mods modtables modscript modsprite moddiff forms fixes snapshot; do $CC -O2 -w -c -I"$R/src/core" src/core/$f.c -o "$BUILD/objc/$f.o"; done
for f in front settings menu_items menu_stub cheats cheats_db ui report; do $CC $OPT -c -I"$R/src/core" -I"$R/src/app" $SDLI src/app/$f.c -o "$BUILD/objf/$f.o"; done
$CC "$BUILD"/obj9/*.o "$BUILD"/obj7/*.o "$BUILD"/objc/*.o "$BUILD"/objf/*.o $SDLL -lSDL3 -lm -pthread -o "$BUILD/dbz"
echo "built $BUILD/dbz"
