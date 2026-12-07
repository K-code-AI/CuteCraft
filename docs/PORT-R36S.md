# Porting to the R36S

Target: an R36S-style RK3326 handheld (4 × Cortex-A35 @ 1.3 GHz, Mali-G31 MP2, 1 GB RAM
shared between CPU and GPU, 640 × 480 panel) running EmuELEC 4.7. The system partition is
a read-only squashfs and there is no compiler on it, so the binary is built elsewhere and
dropped in as a Ports entry.

## Building

```sh
make device            # or: sh tools/build-device.sh
```

That cross-compiles every source with `aarch64-linux-gnu-gcc` (`-Os`, `--gc-sections`),
links against generated stubs, and assembles `build/device/ports/foxcraft/`:

```
foxcraft.sh      launcher, shown in the Ports menu
foxcraft         the game
foxcraft.cfg     optional defaults, copied when present
saves/           written by the game at run time
```

### Why the link uses stub libraries

The device's `libSDL2`, `libEGL` and `libGLESv2` are not available to a desktop linker, so
`tools/build-device.sh` collects the SDL/EGL/GLES symbols the objects actually reference,
defines them in throwaway shared objects carrying the right SONAMEs, and links against
those. The stubs are only ever used at link time. **Never copy `device/stubs/` to the
device** — the loader must find the real libraries.

The stub SONAMEs default to what the image ships. Confirm once on the device and override
if they differ:

```sh
ssh root@<device-ip> 'ls /usr/lib | grep -E "SDL2|libEGL|libGLES"'
SDL_SONAME=libSDL2.so.0 EGL_SONAME=libEGL.so.1 GLES_SONAME=libGLESv2.so.1 \
  sh tools/build-device.sh
```

The Khronos and SDL2 *headers* come from the desktop (`-idirafter`, so they can never
shadow the cross sysroot's libc). They are architecture neutral, but they are not version
neutral: the device SDL2 is from the 2.0.9 era, so any call newer than that will link
against a stub and then fail to resolve on boot. Keep to the 2.0.9 API.

## Installing

```sh
sh tools/install-port.sh /mnt/sdcard                  # SD card in this machine
DEVICE=root@<device-ip> sh tools/install-port.sh      # or over ssh
```

Then restart EmulationStation so Ports gets rescanned. If the entry does not appear, move
`foxcraft.sh` up one level into `ROMS/ports/` — the scanner's treatment of subfolders has
changed between EmuELEC releases.

## Running

The launcher resolves its own directory, so the folder can live anywhere on the ROM
partition, and it writes saves to `saves/` beside itself because that is writable.

| Variable | Default | Notes |
| --- | --- | --- |
| `SDL_VIDEODRIVER` | `kmsdrm` | The panel is driven through DRM/KMS. If nothing appears, try removing it, or `x11` with the X addon. |
| `LIBGL_DRIVERS_PATH` | `/usr/lib/libgl-dri` | Where the Mali driver lives on EmuELEC. |
| `SDL_GAMECONTROLLERCONFIG_FILE` | `gamecontrollerdb.txt` beside the launcher | Only used when that file exists. |

The built-in gamepad on these units is frequently missing from the SDL2 build's mapping
table, which shows up as a pad that does nothing or has its buttons scrambled. Drop a
`gamecontrollerdb.txt` next to the launcher with the R36S mapping line and the launcher
picks it up automatically.

Check the run from a shell rather than from the menu, so the output is visible:

```sh
ssh root@<device-ip>
cd /storage/roms/ports/foxcraft && ./foxcraft --fullscreen --savedir ./saves
```

`--verbose` logs the GL context, the framebuffer size and the number of chunks generated,
which answers most "black screen" reports before looking anywhere else.

## Tuning when a preset is too slow

Order matters: each step costs less than the previous one.

1. `render_scale 50` in `foxcraft.cfg` — half-resolution render upscaled to the panel.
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
| Fails to start, loader complains about a `.so` | A stub SONAME does not match the device. List `/usr/lib` and rebuild with the right `*_SONAME`. |
| Starts, black screen, no error | Wrong `SDL_VIDEODRIVER`, or the Mali driver is not on `LIBGL_DRIVERS_PATH`. Run from ssh with `--verbose`. |
| `SDL_GL_CreateContext` fails | The request asks for more than ES 2.0 can give — depth bits, a profile mask, or a core-context flag. All must stay at the ES 2.0 defaults in `src/gl.c`. |
| Pad does nothing | Missing gamepad mapping, see above. |
| Runs at a few fps at first, then settles | Chunk generation. It is capped at one mesh per frame on purpose so the frame rate never stalls. |
| Builds disappear after a reboot | The save folder is not where the launcher expects; check that the partition mounted read-write. |

## What has not been verified on hardware

The cross build, the stub trick and the port layout are exercised on a desktop, but nothing
has yet been booted on an actual R36S. The values above are the EmuELEC 4.7 conventions,
not measurements — treat the first boot as the moment to check each `SDL_*` and
`*_SONAME` assumption.
