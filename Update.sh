#!/bin/sh
# Linux / Steam Deck updater, started by the game's update window (same protocol as installer/update.ps1):
#   sh Update.sh stage <tag> <project folder>    download + build in update/stage while the game runs; progress in update/status.txt
#   sh Update.sh finish <tag> <project folder>   after the game closed: keep the old version in update/previous/<ver>, swap the files in, start the game
MODE="$1"; TAG="$2"; DEST="${3:-$(cd "$(dirname "$0")" && pwd)}"; GAME="${4:-$DEST/game}"      # GAME: where dbz lives (<project>/game, or <project>/build in a development tree)
REPO="mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced"
cd "$DEST" || exit 1
mkdir -p update; LOG=update/update.log
st() { printf '%s\n%s\n%s\n' "$1" "$2" "$3" > update/status.txt.tmp && mv update/status.txt.tmp update/status.txt; echo "[$1] $2% $3" >> "$LOG"; }
fail() { st error 0 "$1"; exit 1; }
PARTS="Install.bat Install.sh Update.bat Update.sh LICENSE NOTICE VERSION README.md Cargo.toml Cargo.lock .gitattributes installer scripts src tools docs release"
VER="${TAG#v}"
if [ "$MODE" = stage ]; then
  : > "$LOG"
  ROM=rom/game.nds; [ -f "$ROM" ] || ROM="$(ls rom/*.nds 2>/dev/null | head -n1)"; [ -n "$ROM" ] || fail "No ROM in the rom folder: run Install.sh once."
  st working 3 "Downloading the new version"
  TMP="$(mktemp -d)"
  curl -fL "https://github.com/$REPO/releases/download/$TAG/release-$VER.zip" -o "$TMP/r.zip" 2>>"$LOG" || curl -fL "https://github.com/$REPO/archive/refs/tags/$TAG.zip" -o "$TMP/r.zip" 2>>"$LOG" || fail "The download did not work (no internet?)."
  unzip -q "$TMP/r.zip" -d "$TMP/x" || fail "The download is not a zip."
  SRC="$TMP/x"; [ -f "$SRC/src/app/front.c" ] || SRC="$(dirname "$(find "$TMP/x" -maxdepth 3 -path '*src/app/front.c' | head -n1)")/../.."
  [ -f "$SRC/src/app/front.c" ] || fail "The download is not a release of this project."
  [ -z "$(find "$TMP/x" \( -name '*.exe' -o -name '*.dll' -o -name '*.nds' \) | head -n1)" ] || fail "The download contains program or ROM files: refused."
  st working 8 "Preparing the build folder"
  rm -rf update/stage; mkdir -p update/stage/rom
  for p in $PARTS; do [ -e "$SRC/$p" ] && cp -a "$SRC/$p" "update/stage/$p"; done
  cp -f "$ROM" update/stage/rom/game.nds; rm -rf "$TMP"
  st working 12 "Building (a few minutes, you can keep playing)"
  ( cd update/stage && sh Install.sh rom/game.nds ) >> "$LOG" 2>&1 || fail "The new version could not be built (see update/update.log)."
  [ -x update/stage/game/dbz ] || fail "The new version could not be built (see update/update.log)."
  st ready 100 "Version $VER is ready"
else
  sleep 2
  [ -x update/stage/game/dbz ] || fail "There is no prepared update."
  DATA="$GAME/data"; [ -d "$DATA" ] || { [ -d extracted ] && DATA=extracted; }
  OLD="$(cat VERSION 2>/dev/null || echo unknown)"; PREV="update/previous/$OLD"; rm -rf "$PREV"; mkdir -p "$PREV/game"
  for p in $PARTS; do [ -e "$p" ] && cp -a "$p" "$PREV/"; done
  cp -a "$GAME/dbz" "$GAME/version.txt" "$PREV/game/" 2>/dev/null
  for p in $PARTS; do [ -e "update/stage/$p" ] && { rm -rf "$p"; cp -a "update/stage/$p" "$p"; }; done
  cp -f update/stage/game/dbz "$GAME/dbz"; cp -f update/stage/game/version.txt "$GAME/version.txt"
  [ -f update/stage/game/dbzpack ] && { rm -f "$GAME/dbzpack"; cp -f update/stage/game/dbzpack "$GAME/dbzpack"; }      # (removed first: the mod editor may be running)
  rm -rf "$DATA"; mv update/stage/game/data "$DATA"
  rm -rf update/stage; echo "updated $OLD -> $TAG" >> "$LOG"
  (cd "$GAME" && nohup ./dbz >/dev/null 2>&1 &)
fi
