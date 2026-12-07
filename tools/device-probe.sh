#!/bin/bash
# CuteCraft device probe. Copy this file to the card, run it, and hand back the log it
# writes next to itself. Nothing is installed, changed or deleted; every command is a
# read, and anything that needs root is marked rather than attempted.
#
#   sh /storage/roms/ports_scripts/device-probe.sh      # over ssh
#   device-probe                                        # or pick it in the Ports menu
#
# Log: <the folder this script lives in>/device-probe.log

SCRIPT_PATH=$0
[ -n "${BASH_SOURCE:-}" ] && SCRIPT_PATH=${BASH_SOURCE}
SCRIPT_DIR="$( cd -- "$( dirname -- "$SCRIPT_PATH" )" >/dev/null 2>&1 && pwd )"
LOG="$SCRIPT_DIR/device-probe.log"

# Truncate, then send everything - including the shell's own error messages - to the log
# and to whatever console happens to be attached. Process substitution needs bash, so
# fall back to a plain redirect when ES runs this with a smaller shell.
: > "$LOG" 2>/dev/null
if [ -n "$BASH_VERSION" ]; then
  exec > >(tee -a "$LOG") 2>&1
else
  exec >> "$LOG" 2>&1
fi
echo "cutecraft device probe"
echo "script:  $SCRIPT_PATH"
echo "log:     $LOG"
echo "date:    $(date 2>/dev/null || echo 'no date command')"

# Run one command, label it, never abort the probe over a failure.
sec() { printf '\n===== %s =====\n' "$1"; }
run() { printf '$ %s\n' "$*"; eval "$@" 2>&1 || printf '(exit %s)\n' "$?"; }
note() { printf '%s\n' "$*"; }

sec "os"
run "cat /etc/os-release"
run "cat /etc/*version 2>/dev/null | head -5"
run "uname -a"
run "uname -m"
run "cat /proc/cmdline"
run "cat /proc/device-tree/model 2>/dev/null; echo"

sec "cpu and memory"
run "head -20 /proc/cpuinfo"
run "head -3 /proc/meminfo"

sec "c library"
# Executing glibc prints its own version, which is the number the loader complains about.
run 'for c in /lib/libc.so.6 /usr/lib/libc.so.6 /lib64/libc.so.6; do
       [ -e "$c" ] && { printf "%s: " "$c"; "$c" 2>&1 | head -2; }
     done'
run "ldd --version 2>&1 | head -2"
run 'ls -l /lib/ld-linux*.so* /usr/lib/ld-linux*.so* 2>/dev/null'
run 'strings -a /usr/lib/libc.so.6 2>/dev/null | grep -oE "^GLIBC_2\.[0-9]+$" | sort -uV | tail -6'

sec "scripting tools we may rely on"
for t in bash sh dash readlink tee timeout df mount ps grep sed awk find stat; do
  printf '%-10s %s\n' "$t" "$(command -v "$t" 2>/dev/null || echo missing)"
done

sec "graphics drivers and libraries"
run "ls -l /dev/dri 2>/dev/null"
run "ls -l /dev/fb* 2>/dev/null"
run "cat /sys/class/drm/card0/device/uevent 2>/dev/null"
run "ls /usr/lib/dri 2>/dev/null | head -20"
run "ls /usr/lib/libgl-dri 2>/dev/null | head -20"
run 'ls -l /usr/lib/*mali* /usr/lib/*/libmali* 2>/dev/null | head -10'
# The three names cutecraft links against. The symlink arrow is what the loader sees.
for pat in 'libSDL2*' 'libEGL*' 'libGLESv2*' 'libgbm*' 'libdrm*'; do
  printf '\n-- %s --\n' "$pat"
  run "ls -l /usr/lib/$pat /usr/lib64/$pat /lib/$pat 2>/dev/null | head -12"
done
# SONAME per file, since a symlink name and a SONAME can disagree.
printf '\n-- sonames --\n'
for f in $(ls /usr/lib/libSDL2* /usr/lib/libEGL* /usr/lib/libGLESv2* 2>/dev/null | grep -v '\.a$' | head -12); do
  if command -v readelf >/dev/null 2>&1; then
    printf '%-40s %s\n' "$f" "$(readelf -d "$f" 2>/dev/null | sed -n 's/.*SONAME.*\[\(.*\)\].*/\1/p')"
  else
    printf '%-40s %s\n' "$f" "$(strings -a "$f" 2>/dev/null | grep -m1 -E '^lib(SDL2|EGL|GLESv2)[^ ]*\.so[.0-9]*$')"
  fi
done
run "strings -a /usr/lib/libSDL2* 2>/dev/null | grep -m1 -E '^2\.0\.[0-9]+$'"

sec "environment the port inherits"
run "env | grep -iE 'SDL|^GL|DRM|WAYLAND|DISPLAY|XDG|LIBGL|PULSE|ALSA' | sort"
run "ls -l /dev/tty0 2>/dev/null"
run "cat /proc/asound/cards 2>/dev/null"
run "ls -l /dev/snd 2>/dev/null"

sec "what is running"
run "ps 2>/dev/null | grep -iE 'emulationstation|weston|sway|Xorg|gptokeyb|kms' | grep -v grep"
run "systemctl is-active emustation 2>/dev/null; systemctl is-active weston 2>/dev/null; systemctl is-active sway 2>/dev/null"

sec "input devices"
run "ls -l /dev/input 2>/dev/null"
run "ls -l /dev/input/by-id /dev/input/by-path 2>/dev/null"
run "cat /proc/bus/input/devices 2>/dev/null"
run 'find /usr /storage /opt -maxdepth 5 -name "gamecontrollerdb.txt" 2>/dev/null | head -5'

sec "storage"
run "df -T \"$SCRIPT_DIR\" 2>/dev/null || df \"$SCRIPT_DIR\""
run "mount 2>/dev/null | grep -iE 'roms|storage|media'"
run "ls -ld /storage/roms /storage/roms/ports /storage/roms/ports_scripts 2>/dev/null"
run "ls -l \"$SCRIPT_DIR\""
# Symlink support decides whether the launcher can paper over a library-name mismatch.
if ln -s "$SCRIPT_DIR" "$SCRIPT_DIR/.probe-symlink-test" 2>/dev/null; then
  note "symlinks here: yes"
  rm -f "$SCRIPT_DIR/.probe-symlink-test"
else
  note "symlinks here: NO (the card is probably FAT)"
fi

sec "cutecraft binary"
BIN="$SCRIPT_DIR/cutecraft/cutecraft"
[ -x "$BIN" ] || BIN="$SCRIPT_DIR/cutecraft"
if [ -x "$BIN" ]; then
  run "ls -l \"$BIN\""
  # The loader's own complaint is the most useful line in this file.
  run "timeout 20 \"$BIN\" --help; echo \"status: \$?\""
  run 'timeout 60 "$BIN" --headless --frames 3 --savedir /tmp --screenshot /tmp/probe.ppm; echo "status: $?"'
  run "ls -l /tmp/probe.ppm 2>/dev/null"
else
  note "no executable at $SCRIPT_DIR/cutecraft/cutecraft or $SCRIPT_DIR/cutecraft"
fi

sec "done"
echo "Attach this file to the chat: $LOG"
echo "If Ports ate the console, the file is still complete."
