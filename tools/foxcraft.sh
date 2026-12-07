#!/bin/sh
# Launcher for the EmuELEC Ports menu. Everything lives beside this script; the ROM
# partition is writable, so saves go there rather than to the read-only system side.
DIR=$(dirname "$(readlink -f "$0")")

cd "$DIR" || exit 1

# The RK3326 talks to the panel through DRM/KMS. EmuELEC's SDL2 usually picks this on its
# own; forcing it keeps behaviour identical across releases. If the window never appears,
# try SDL_VIDEODRIVER=x11 with the X addon, or drop the line.
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-kmsdrm}
export LIBGL_DRIVERS_PATH=${LIBGL_DRIVERS_PATH:-/usr/lib/libgl-dri}
# The stock SDL2 on these images often has no mapping for the built-in gamepad. Drop a
# gamecontrollerdb.txt beside this script and it is handed to SDL; SDL_GAMECONTROLLERCONFIG
# takes a single mapping line, so a file has to go through the _FILE variable.
if [ -f "$DIR/gamecontrollerdb.txt" ]; then
  export SDL_GAMECONTROLLERCONFIG_FILE=${SDL_GAMECONTROLLERCONFIG_FILE:-$DIR/gamecontrollerdb.txt}
fi

exec "$DIR/foxcraft" --fullscreen --savedir "$DIR/saves" "$@"
