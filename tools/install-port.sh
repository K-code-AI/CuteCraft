#!/bin/sh
# Put the built port where the device can see it.
#
#   sh tools/install-port.sh /run/media/kaida/7578-C281   # copy to a mounted SD card
#   DEVICE=root@192.168.1.42 sh tools/install-port.sh     # push over ssh
#
# Builds first if there is nothing to install yet. EmuELEC's system side is a read-only
# squashfs; ports_scripts lives on the writable card, which is why saves go there too.
#
# Layout, with the launcher one level above the game - that is how EmulationStation
# matches a Ports entry to its script:
#
#   <card>/ports_scripts/cutecraft.sh
#   <card>/ports_scripts/cutecraft/cutecraft
#   <card>/ports_scripts/cutecraft/saves/
set -eu

BUILD=${BUILD:-build/device}
ROOT="$BUILD/ports_scripts"
PORT="$ROOT/cutecraft"
REMOTE_DIR=${REMOTE_DIR:-/storage/roms/ports_scripts}

[ -x "$PORT/cutecraft" ] || sh tools/build-device.sh

# Saves already on the card are the player's worlds; never overwrite or remove them.
copy_port() {
  to="$1"
  mkdir -p "$to" "$to/cutecraft"
  cp -f "$PORT/cutecraft" "$to/cutecraft/cutecraft"
  cp -f "$ROOT/cutecraft.sh" "$to/cutecraft.sh"
  if [ -f "$PORT/cutecraft.cfg" ]; then cp -f "$PORT/cutecraft.cfg" "$to/cutecraft/cutecraft.cfg"; fi
}

if [ "${1:-}" != "" ] && [ -d "${1:-}" ]; then
  dest="${1%/}/ports_scripts"
  echo "==> copying to $dest"
  copy_port "$dest"
  echo "Done. Eject cleanly, then restart EmulationStation to rescan Ports."
  echo "If it will not open, the reason is in $dest/cutecraft.log."
  exit 0
fi

if [ "${DEVICE:-}" != "" ]; then
  echo "==> pushing to $DEVICE:$REMOTE_DIR"
  ssh "$DEVICE" "mkdir -p $REMOTE_DIR/cutecraft"
  scp -q "$PORT/cutecraft" "$DEVICE:$REMOTE_DIR/cutecraft/cutecraft"
  scp -q "$ROOT/cutecraft.sh" "$DEVICE:$REMOTE_DIR/cutecraft.sh"
  if [ -f "$PORT/cutecraft.cfg" ]; then scp -q "$PORT/cutecraft.cfg" "$DEVICE:$REMOTE_DIR/cutecraft/"; fi
  echo "Done. Restart EmulationStation on the device to rescan Ports:"
  echo "  ssh $DEVICE 'systemctl restart emustation'   # or killall emulationstation"
  exit 0
fi

cat >&2 <<'USAGE'
usage: sh tools/install-port.sh <sd-card-mount>
   or: DEVICE=root@<ip> sh tools/install-port.sh

Give the mount point of the SD card (the partition holding ports_scripts/), or a DEVICE
host to copy over ssh. Nothing was installed.
USAGE
exit 2
