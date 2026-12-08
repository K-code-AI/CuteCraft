#!/bin/sh
# Cross-compile CuteCraft for the R36S (RK3326, aarch64) and assemble the EmuELEC port.
#
#   sh tools/build-device.sh                    # -> build/device/ports_scripts/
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

NAME=cutecraft
CC=${CROSS_CC:-aarch64-linux-gnu-gcc}
READELF=${READELF:-${CC%-gcc}-readelf}
command -v "$READELF" >/dev/null 2>&1 || READELF=readelf
BUILD=${BUILD:-build/device}
STUBS=${STUBS:-$BUILD/stubs}
# Layout EmulationStation expects under ROMS: the launcher in ports_scripts, the game in a
# folder of the same name beside it. Copy the *contents* of PORT_ROOT to the card.
PORT_ROOT="$BUILD/ports_scripts"
PORT="$PORT_ROOT/$NAME"
# The R36S image runs this glibc; anything newer in the ELF means an instant exit.
GLIBC_FLOOR=${GLIBC_FLOOR:-2.36}
# The Khronos and SDL headers are architecture neutral, so the host copies are reused.
# -idirafter keeps them behind the cross sysroot so they cannot shadow libc headers.
HOST_INC=${HOST_INC:-/usr/include}

command -v "$CC" >/dev/null 2>&1 || {
  echo "error: $CC not found. Install an aarch64 cross toolchain, or set CROSS_CC." >&2
  exit 1
}

mkdir -p "$STUBS" "$BUILD/obj" "$PORT/saves"

# ---------------------------------------------------------------- objects
echo "==> compiling ($CC)"
for f in src/*.c; do
  o="$BUILD/obj/$(basename "$f" .c).o"
  # shellcheck disable=SC2086
  "$CC" -std=c11 -D_GNU_SOURCE -DFOX_DEVICE -Wall -Wextra -Wshadow -Wno-unused-parameter \
        -Wno-unused-function -Os -ffunction-sections -fdata-sections -Isrc \
        -include tools/glibc-floor.h \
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

# SONAMEs have to match what the device actually ships, otherwise the loader gives up
# before main() runs. These are the names on EmuELEC 4.7 (checked with
# tools/device-probe.sh; the EGL and GLES ones are symlinks into the Mali blob):
#   /lib/libSDL2-2.0.so.0   libSDL2 2.28.5, no libSDL2.so.0 anywhere
#   /usr/lib/libEGL.so.1
#   /usr/lib/libGLESv2.so.2
SDL_SONAME=${SDL_SONAME:-libSDL2-2.0.so.0}
EGL_SONAME=${EGL_SONAME:-libEGL.so.1}
GLES_SONAME=${GLES_SONAME:-libGLESv2.so.2}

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

# ---------------------------------------------------------------- checks
# Every versioned dependency has to exist on the device. tools/glibc-floor.h pins the
# calls that would otherwise drag in a version newer than the image, and this is where a
# new one gets caught: on the build machine, not on the handheld.
needed=$("$READELF" -d "$BUILD/$NAME" | awk -F'[][]' '/NEEDED/{printf "%s ", $2}')
echo "  needs:   $needed"
worst=$("$READELF" -V "$BUILD/$NAME" 2>/dev/null | grep -oE 'GLIBC_2\.[0-9]+' |
        sed 's/GLIBC_2\.//' | sort -n | tail -1)
worst=${worst:-0}
if [ "$worst" -gt "${GLIBC_FLOOR#2.}" ]; then
  echo "error: binary requires GLIBC_2.$worst but the device has $GLIBC_FLOOR." >&2
  echo "Pin the symbols below in tools/glibc-floor.h the way the others are pinned:" >&2
  "$READELF" --dyn-syms "$BUILD/$NAME" | grep -E "GLIBC_2\.($worst)" | sed 's/^/  /' >&2
  exit 1
fi
echo "  glibc:   needs at most 2.$worst (device has $GLIBC_FLOOR)"

# ---------------------------------------------------------------- package
echo "==> packaging port"
install -m 755 "$BUILD/$NAME" "$PORT/$NAME"
install -m 755 tools/cutecraft.sh "$PORT_ROOT/$NAME.sh"
if [ -f cutecraft.cfg ]; then install -m 644 cutecraft.cfg "$PORT/cutecraft.cfg"; fi

echo
echo "==> result"
file "$BUILD/$NAME" | sed 's|.*: ||'
ls -l "$BUILD/$NAME" | awk '{print "  binary   ", $5, "bytes"}'
echo "  port:    $PORT_ROOT"
echo
echo "Copy both entries to the ROMS partition, launcher and folder side by side:"
echo "  cp -r $PORT_ROOT/. /path/to/SD/ports_scripts/"
echo "which gives"
echo "  /path/to/SD/ports_scripts/$NAME.sh"
echo "  /path/to/SD/ports_scripts/$NAME/$NAME"
echo "  /path/to/SD/ports_scripts/$NAME/saves/"
echo "then restart EmulationStation to rescan Ports. If it still will not open, read"
echo "ports_scripts/$NAME.log next to the launcher."
