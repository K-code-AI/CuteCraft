#!/bin/sh
# Cross-compile Foxcraft for the R36S (RK3326, aarch64) and assemble the EmuELEC port folder.
#
#   sh tools/build-device.sh                    # -> build/device/ports/foxcraft/
#   CROSS_CC=... BUILD=... sh tools/build-device.sh
#
# EmuELEC 4.7 ships no compiler, so the binary is built here. The device's SDL2, EGL and
# GLES2 are not available to link against, so this generates stub shared objects that carry
# the right SONAMEs and just exist to satisfy the link. At run time the loader picks up the
# real libraries on the device, which is why the stubs must never be copied over.
#
# The SDL2 headers used are the host's, so only API that already existed in SDL 2.0.9 may be
# used; newer calls would link against a stub and then fail to resolve on the device.
set -eu

NAME=foxcraft
CC=${CROSS_CC:-aarch64-linux-gnu-gcc}
BUILD=${BUILD:-build/device}
STUBS=${STUBS:-device/stubs}
PORT="$BUILD/ports/$NAME"
# The Khronos and SDL headers are architecture neutral, so the host copies are reused.
# -idirafter keeps them behind the cross sysroot so they cannot shadow libc headers.
HOST_INC=${HOST_INC:-/usr/include}

command -v "$CC" >/dev/null 2>&1 || {
  echo "error: $CC not found. Install an aarch64 cross toolchain, or set CROSS_CC." >&2
  exit 1
}

mkdir -p "$STUBS" "$BUILD/obj" "$PORT"

# ---------------------------------------------------------------- objects
echo "==> compiling ($CC)"
for f in src/*.c; do
  o="$BUILD/obj/$(basename "$f" .c).o"
  # shellcheck disable=SC2086
  "$CC" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wshadow -Wno-unused-parameter \
        -Wno-unused-function -Os -ffunction-sections -fdata-sections -Isrc \
        $(pkg-config --cflags sdl2 egl glesv2) -idirafter "$HOST_INC" -c "$f" -o "$o"
done

# ---------------------------------------------------------------- link stubs
# Collect every SDL/EGL/GLES symbol the objects want that libc will not provide, then
# define each one in a throwaway library. Symbol signatures do not matter: the stub code
# never runs.
nm -u "$BUILD"/obj/*.o | awk '{print $NF}' | sort -u |
  grep -E '^(SDL_|egl|gl)' > "$BUILD/undef.txt" || true

if [ ! -s "$BUILD/undef.txt" ]; then
  echo "error: no SDL/EGL/GLES symbols found; the object list looks wrong." >&2
  exit 1
fi

gen_stub() {
  out="$1"; shift
  : > "$BUILD/stub.c"
  while read -r sym; do
    [ -n "$sym" ] || continue
    case "$sym" in
      "$1"*) echo "void $sym(void) {}" >> "$BUILD/stub.c" ;;
    esac
  done < "$BUILD/undef.txt"
  "$CC" -shared -fPIC -o "$out" -Wl,-soname,"$(basename "$out")" "$BUILD/stub.c"
}

# SONAMEs must match what the device actually ships, otherwise the loader fails before
# main() runs. Check once on the device and override here if they differ:
#   ssh root@r36s 'ls /usr/lib | grep -E "SDL2|libEGL|libGLES"'
SDL_SONAME=${SDL_SONAME:-libSDL2.so.0}
EGL_SONAME=${EGL_SONAME:-libEGL.so.1}
GLES_SONAME=${GLES_SONAME:-libGLESv2.so.1}

gen_stub "$STUBS/$SDL_SONAME"  SDL_
gen_stub "$STUBS/$EGL_SONAME"  egl
gen_stub "$STUBS/$GLES_SONAME" gl
missing=$(while read -r sym; do
  case "$sym" in SDL_*|egl*|gl*) : ;; *) echo "$sym" ;; esac
done < "$BUILD/undef.txt")
if [ -n "$missing" ]; then
  echo "note: non-graphics undefined symbols left to libc/libm:"
  echo "$missing" | sed 's/^/  /'
fi

# ---------------------------------------------------------------- link
echo "==> linking"
"$CC" -o "$BUILD/$NAME" "$BUILD"/obj/*.o \
  "$STUBS/$SDL_SONAME" "$STUBS/$EGL_SONAME" "$STUBS/$GLES_SONAME" \
  -Wl,--gc-sections -lm

# ---------------------------------------------------------------- package
echo "==> packaging port"
install -m 755 "$BUILD/$NAME" "$PORT/$NAME"
install -m 755 tools/foxcraft.sh "$PORT/foxcraft.sh"
[ -f foxcraft.cfg ] && install -m 644 foxcraft.cfg "$PORT/foxcraft.cfg"
mkdir -p "$PORT/saves"

echo
echo "==> result"
file "$BUILD/$NAME" | sed 's|.*: ||'
ls -l "$BUILD/$NAME" | awk '{print "  binary   ", $5, "bytes"}'
echo "  needs:   $(readelf -d "$BUILD/$NAME" | awk -F'[][]' '/NEEDED/{printf "%s ", $2}')"
echo "  port:    $PORT"
echo
echo "Copy the folder to the SD card:"
echo "  cp -r $PORT /path/to/SD/ROMS/ports/"
echo "If Ports does not list it, move foxcraft.sh up one level into ROMS/ports/."
