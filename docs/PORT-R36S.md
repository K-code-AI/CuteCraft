# Porting to the R36S

Target: an R36S-style RK3326 handheld (4 × Cortex-A35 @ 1.3 GHz, Mali-G31 MP2, 1 GB RAM
shared between CPU and GPU, 640 × 480 panel) running EmuELEC 4.7. The system partition is a
read-only squashfs and there is no compiler on it, so the binary is built elsewhere and
dropped in as a Ports entry.

Everything below marked *measured* came from `tools/device-probe.sh` run on the unit itself
— a 2023-08-18 clone with integrated emuMMC, so the only writable storage is the SD card.
Run it again and it writes `device-probe.log` next to itself; that log is what to send when
something does not boot.

## Building

```sh
make device            # or: sh tools/build-device.sh
```

That cross-compiles every source with `aarch64-linux-gnu-gcc` (`-Os`, `--gc-sections`),
links against generated stubs, checks the result, and assembles `build/device/ports_scripts/`:

```
cutecraft.sh          launcher, shown in the Ports menu
cutecraft/cutecraft    the game
cutecraft/saves/      written by the game at run time
cutecraft.cfg         optional defaults, copied when present
```

### Why the link uses stub libraries

The device's `libSDL2`, `libEGL` and `libGLESv2` are not available to a desktop linker, so
`tools/build-device.sh` collects the SDL/EGL/GLES symbols the objects actually reference,
defines them in throwaway shared objects carrying the right SONAMEs, and links against
those. The stubs are only ever used at link time. **Never copy `build/device/stubs/` to the
device** — the loader must find the real libraries.

The SONAMEs default to what this image ships (measured):

| Needed by the binary | On the device |
| --- | --- |
| `libSDL2-2.0.so.0` | `/lib/libSDL2-2.0.so.0`, SDL2 2.28.5. There is no `libSDL2.so.0`. |
| `libEGL.so.1` | `/usr/lib/libEGL.so.1` → `libmali.so` |
| `libGLESv2.so.2` | `/usr/lib/libGLESv2.so.2` → `libmali.so` |

`/usr/lib/dri` is empty: this is the proprietary Mali blob, so GLES 2.0 only, never a
desktop GL context. Override on the command line if a different image is used:

```sh
SDL_SONAME=libSDL2-2.0.so.0 EGL_SONAME=libEGL.so.1 GLES_SONAME=libGLESv2.so.2 \
  sh tools/build-device.sh
```

### The glibc floor

The image runs glibc 2.36. A cross toolchain on a current host binds ordinary calls —
`sqrtf`, `atan2f`, `sscanf` through its C23 redirect — to symbol versions newer than that,
and the loader then exits before `main()` with `version 'GLIBC_2.38' not found`. That looks
exactly like a port that closes on its own. `tools/glibc-floor.h` pins those calls to the
oldest aarch64 glibc version, and the build script refuses to package anything that still
requires more than `GLIBC_FLOOR` (default 2.36):

```
  needs:   libSDL2-2.0.so.0 libEGL.so.1 libGLESv2.so.2 libm.so.6 libc.so.6
  glibc:   needs at most 2.34 (device has 2.36)
```

The SDL2 *headers* come from the desktop (`-idirafter`, so they can never shadow the cross
sysroot's libc). They are architecture neutral but not version neutral: the device SDL2 is
2.28.5, so anything newer than that will link against a stub and fail to resolve on boot.
The code sticks to calls that existed long before both.

## Installing

```sh
sh tools/install-port.sh /run/media/<user>/<card-label>      # SD card in this machine
DEVICE=root@<device-ip> sh tools/install-port.sh             # or over ssh
```

The launcher goes in `ports_scripts/`, the game in a folder of the same name one level
down, which is how EmulationStation pairs a Ports entry with its script:

```
/storage/roms/ports_scripts/cutecraft.sh
/storage/roms/ports_scripts/cutecraft/cutecraft
/storage/roms/ports_scripts/cutecraft/saves/
```

Restart EmulationStation afterwards so Ports gets rescanned.

## Running

The card is vfat: no symlinks, no exec bits, no case sensitivity. Anything the launcher has
to create — the loader aliases, the log — goes to `/tmp` or beside the script.

| Variable | Default | Notes |
| --- | --- | --- |
| `SDL_VIDEODRIVER` | `kmsdrm` | The panel is driven through DRM/KMS. If nothing appears, try removing it, or `x11` with the X addon. |
| `SDL_GAMECONTROLLERCONFIG_FILE` | `gamecontrollerdb.txt` in the game folder or beside the launcher | Only used when that file exists; the game also looks on its own. |
| `LD_LIBRARY_PATH` | `/tmp/cutecraft-lib` | Aliases the launcher creates for SONAMEs an older build asked for. |
| `CUTECRAFT_ARGS` | empty | Extra arguments for the binary, e.g. `--verbose` or `--world small`. |

stdout and stderr are appended to `ports_scripts/cutecraft.log`, because EmulationStation
reclaims the console the moment the port exits and a crash that prints nothing is
undebuggable. Read that file first for any report of "it closes right away":

```sh
tail -30 /storage/roms/ports_scripts/cutecraft.log
```

`--verbose` logs the video driver, the GL context, the framebuffer size, which gamepad was
found and how it was reached, and which block the crosshair is on.

## Gamepad

The built-in pad shows up as `play_joystick` with vendor and product id 0000, which no
stock mapping table matches. SDL2 therefore reports it as *not* a game controller, and a
game that only opens game controllers sees no pad at all. CuteCraft does both: it loads
whichever `gamecontrollerdb.txt` it can find — beside the binary, the current directory,
`/usr/config/SDL-GameControllerDB/`, `/storage/roms/ports/PortMaster/` — and when nothing
matches it opens the joystick raw and reads the ordinary Linux button and axis order, dpad
as hat or as buttons. That path needs no database at all, which is also how an 8BitDo works
on a desktop that has no controller db installed.

The shell labels its face buttons against the kernel's numbering: the button printed `Y`
arrives as number 2 and the one printed `X` as number 3. When CuteCraft opens a
`play_joystick` raw it trades those two back, so in-game `X` and `Y` mean the buttons the
shell marks - flight sits on the button printed `Y`, the inventory on the one printed `X`.

The device build (`-DFOX_DEVICE`, set by `tools/build-device.sh`) compiles the keyboard
out entirely. The R36S kernel mirrors some face buttons onto the keyboard as real key
events, so a mirrored `x` keydown can quit the game the instant the pad's `X` opens the
inventory. The on-screen keyboard is driven by pad actions, not key events, so it keeps
working with the physical keyboard gone.

## Tuning when a preset is too slow

Order matters: each step costs less than the previous one.

1. `render_scale 50` in `cutecraft.cfg` — half-resolution render upscaled to the panel.
   Usually buys the most headroom for the least harm, because pixel art survives it.
2. `view_distance` — pull it in. Fog is already hiding the edge, so this mostly costs
   peripheral terrain.
3. Pick `small` at world creation. Generation, streaming and memory all shrink with it.
4. `fps_cap 30` — halves both CPU and GPU load if the world is dense.

The budget the code is written against is one shader program, two textures, about 80 draw
calls and 150k vertices per frame, one chunk remeshed per frame at most.

## Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| Fails to start, loader complains about a `.so` | A stub SONAME does not match the device. The three names are in the table above; exit code 127 in `cutecraft.log` means a missing library. |
| `version 'GLIBC_2.x' not found` | Something calls into the C library with a version newer than 2.36. The build script pins them; add the symbol to `tools/glibc-floor.h`. |
| Starts, black screen, no error | Wrong `SDL_VIDEODRIVER`, or the GL context is not ES 2. Run with `CUTECRAFT_ARGS=--verbose` and read `cutecraft.log`. |
| `SDL_GL_CreateContext` fails | The Mali blob refused even the explicit ES 2 request `src/gl.c` now makes. The log says which request failed. |
| Pad does nothing | It is unmapped and raw access found nothing — check the `gamepad:` line in the log for the name, axes and button count it saw. |
| Runs at a few fps at first, then settles | Chunk generation. It is capped at one mesh per frame on purpose so the frame rate never stalls. |
| Builds disappear after a reboot | The save folder is not where the launcher expects; check that the card mounted read-write. |
