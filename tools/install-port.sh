#!/bin/sh
# Put the built port folder where the device can see it.
#
#   sh tools/install-port.sh /mnt/sdcard              # copy to a mounted SD card
#   DEVICE=root@192.168.1.42 sh tools/install-port.sh # push over ssh
#
# Builds first if there is nothing to install yet. EmuELEC's system side is a read-only
# squashfs; ROMS/ports lives on the writable FAT/ext4 partition, which is why the saves
# directory sits with the binary.
set -eu

BUILD=${BUILD:-build/device}
PORT="$BUILD/ports/foxcraft"
REMOTE_DIR=${REMOTE_DIR:-/storage/roms/ports}

[ -x "$PORT/foxcraft" ] || sh tools/build-device.sh

if [ "${1:-}" != "" ] && [ -d "${1:-}" ]; then
  dest="${1%/}"
  echo "==> copying to $dest/ports/foxcraft"
  mkdir -p "$dest/ports/foxcraft"
  # The saves folder may hold work in progress; keep whatever is already there.
  cp -f "$PORT/foxcraft" "$PORT/foxcraft.sh" "$dest/ports/foxcraft/"
  [ -f "$PORT/foxcraft.cfg" ] && cp -f "$PORT/foxcraft.cfg" "$dest/ports/foxcraft/"
  echo "Done. Eject cleanly, then restart EmulationStation to rescan Ports."
  exit 0
fi

if [ "${DEVICE:-}" != "" ]; then
  echo "==> pushing to $DEVICE:$REMOTE_DIR/foxcraft"
  ssh "$DEVICE" "mkdir -p $REMOTE_DIR/foxcraft"
  scp -q "$PORT/foxcraft" "$PORT/foxcraft.sh" "$DEVICE:$REMOTE_DIR/foxcraft/"
  [ -f "$PORT/foxcraft.cfg" ] && scp -q "$PORT/foxcraft.cfg" "$DEVICE:$REMOTE_DIR/foxcraft/"
  echo "Done. Restart EmulationStation on the device to rescan Ports:"
  echo "  ssh $DEVICE 'systemctl restart emustation'   # or killall emulationstation"
  exit 0
fi

cat >&2 <<'USAGE'
usage: sh tools/install-port.sh <sd-card-mount>
   or: DEVICE=root@<ip> sh tools/install-port.sh

Give the mount point of the SD card (the partition holding ROMS/), or a DEVICE host to
copy over ssh. Nothing was installed.
USAGE
exit 2
