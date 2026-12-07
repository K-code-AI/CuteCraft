#!/bin/bash
# CuteCraft launcher for EmuELEC 4.7 on the R36S.
#
# EmulationStation runs the .sh and expects the game one level down in a folder of the
# same name:
#
#   /storage/roms/ports_scripts/cutecraft.sh            <- this file
#   /storage/roms/ports_scripts/cutecraft/cutecraft      <- the game
#   /storage/roms/ports_scripts/cutecraft/saves/        <- worlds
#
# The card is vfat: no symlinks, no exec bits, and the system side is a read-only
# squashfs, so anything this script has to create lives in /tmp.
SCRIPT_DIR="$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )"
GAME_DIR="$SCRIPT_DIR/cutecraft"
BIN="$GAME_DIR/cutecraft"
LOG="$SCRIPT_DIR/cutecraft.log"

if [ ! -d "$GAME_DIR" ]; then
  echo "cutecraft: expected the game in $GAME_DIR" | tee -a "$LOG" >&2
  exit 1
fi

# What this port links against, read off the device itself:
#   /lib/libSDL2-2.0.so.0            (2.28.5; there is no libSDL2.so.0)
#   /usr/lib/libEGL.so.1    -> libmali.so
#   /usr/lib/libGLESv2.so.2 -> libmali.so
# The aliases are for copies built before those names were known: without them the
# loader stops with 127 before main(), which looks exactly like "it closes right away".
LIBDIR=/tmp/cutecraft-lib
mkdir -p "$LIBDIR"
alias_lib() { [ -e "$2" ] && ln -sf "$2" "$1" 2>/dev/null; }
alias_lib "$LIBDIR/libSDL2.so.0"   /lib/libSDL2-2.0.so.0
alias_lib "$LIBDIR/libGLESv2.so.1" /usr/lib/libGLESv2.so.2
export LD_LIBRARY_PATH="$LIBDIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# The RK3326 drives the panel through DRM/KMS. EmuELEC's SDL2 usually picks this itself;
# forcing it keeps behaviour identical across releases. Drop the line if you run with the
# X addon instead and the window never appears.
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-kmsdrm}
# A stale inline mapping handed down by the frontend overrides the database SDL would
# otherwise load, so clear it and let the file win.
unset SDL_GAMECONTROLLERCONFIG
for db in "$GAME_DIR/gamecontrollerdb.txt" "$SCRIPT_DIR/gamecontrollerdb.txt"; do
  if [ -f "$db" ]; then
    export SDL_GAMECONTROLLERCONFIG_FILE="$db"
    break
  fi
done

cd "$GAME_DIR" || exit 1
chmod +x "$BIN" 2>/dev/null

{
  echo "=== cutecraft launch $(date '+%Y-%m-%d %H:%M:%S')"
  echo "card:   $SCRIPT_DIR"
  echo "binary: $(ls -l "$BIN" 2>&1)"
} >>"$LOG" 2>&1

# The output is kept because EmulationStation reclaims the console the moment this exits:
# a port that prints nothing and closes looks like one that simply refuses to open.
"$BIN" --fullscreen --savedir "$GAME_DIR/saves" ${CUTECRAFT_ARGS:-} 2>&1 | tee -a "$LOG"
status=${PIPESTATUS[0]}

echo "=== cutecraft exited with $status" >>"$LOG"
exit "$status"
