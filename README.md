# CuteCraft

A small creative block-building game for the R36S handheld (RK3326, Mali-G31, 1 GB RAM,
OpenGL ES 2.0). Dig and place blocks, fly, walk around as a rabbit, a wolf or a panda,
and watch the animals graze across deserts, taigas and jungles. No multiplayer, and the
default worlds are small enough to finish on a device with a D-pad — though an
experimental preset streams a 10000-wide world as far as you walk.

Everything is procedural: the block textures, the font, the animals and the
terrain all come from C code, so the install has **zero asset files**.

## Build and run (desktop)

Needs a C11 compiler, SDL2 dev headers and an EGL/GLES2 driver (any Linux desktop has
them; the game uses only ES 2.0 features).

```sh
make -j8                 # -> build/cutecraft
./build/cutecraft         # windowed 640x480, keyboard + mouse
make check               # headless 3-frame smoke test on the CPU rasteriser
```

Useful switches: `--world small|medium|large|experimental`, `--seed 1234`, `--continue` to jump
straight into the saved world, `--fullscreen`, `--headless --frames N --screenshot
out.ppm`, `--make-config` to write a starting `cutecraft.cfg`, `--help` for the rest.

For checking effects without a pad: `--test-fx` pulls the block out from under the player
every few frames, so a headless shot catches the chips mid-flight, `--test-quit` opens
the exit question so the confirm dialog can be screenshotted, `--test-menu` (with
`--test-kb` for the keyboard) opens the NEW WORLD page, `--test-settings`,
`--test-settings-sub` and `--test-settings-page N` open the Settings page (N = 1 input,
2 camera, 3 video, 4 audio, 5 time), and `--test-loadw` opens LOAD WORLD.

Without `--world` the game opens on a title screen: NEW WORLD names the world on an
on-screen keyboard and picks size and seed; CONTINUE LAST PLAYED and LOAD WORLD, which
lists the saved worlds newest first, sit above it, and all of them pass through a
carousel form picker with a turning 3D preview (the form is a session choice, never
saved). SETTINGS - under the title and in the pause menu - edits every option in
`cutecraft.cfg` on the device: herd limit, sneak mode, auto jump, look sensitivity, camera,
performance, sound, day length and the key bindings, writing the file on every change. Saves are one
checksummed binary file per world (`.sav`) in a `saves` directory next to `cutecraft.cfg`; the old
text-format saves are rejected by design until a release says otherwise. QUITting from the pause menu saves first, then asks
whether to return to the title or close the game; the world also autosaves every
`autosave` seconds of play (default 90, `0` disables).

## Worlds

Size is chosen when a world is created and the whole game reads it from the world spec —
nothing is hard-coded. Every world is 80 blocks tall; the presets only dial the footprint.

| Preset | Size | Chunks | Feel |
| --- | --- | --- | --- |
| small | 96 × 80 × 96 | 36 | a few minutes to walk edge to edge |
| medium | 128 × 80 × 128 | 64 | the default |
| large | 192 × 80 × 192 | 144 | the biggest the device is expected to hold |
| custom | your own | varies | dial the footprint on the New World page |
| experimental | 10000 × 80 × 10000 | streamed | never held in memory; streams as you walk |

Terrain is generated in 16×N×16 chunks, one mesh and one draw call each, streamed in as
you approach and dropped as you leave. Blocks you change are re-meshed on the spot, at
most one chunk per frame.

The world is cut into biomes — ocean, beach, desert, savanna, plains, forest, jungle,
taiga and rocky highlands — from the same noise fields the terrain uses, so the ground,
the plants and the animals all agree on the climate. Deserts grow cactus, taigas wear
snow and spruce, jungles tangle with bamboo, and highlands break stone.

## Blocks

The block library feeds a tabbed inventory that fills the 10-slot hotbar: nine
natural blocks, **all twelve colours of the artist's wheel**, white, black and two greys
with concrete versions, and six wood types — oak, birch, spruce, jungle, acacia, dark oak —
each as log, plank, slab, stair and fence, and clear plus stained glass in every
colour of the wheel, each also as a pane. Placing a block into water replaces the water,
which is how you drain a pond. Meadows grow on their own: tufts of grass, ferns,
wildflowers and mushrooms scatter over the open ground as three-dimensional
sprigs, not flat cards. A plants shelf adds grasses, ferns, bushes, flowers,
mushrooms, wall-clinging vines, leaf blocks and flower pots, none of them solid.
The stone shelf adds sandstone, red sandstone, terracotta, marble, polished stone,
mossy stone, mossy and cracked bricks, snow and clay.
Stone stairs, slabs, capped walls, pillars and marble columns complete the build
shelf, and the wood gate and two-cell door swing open and shut with R2 (or the place key).
Stairs place facing you, and the selection outline hugs each block's real shape,
so a slab, stair, pane, lantern or carpet is marked by its own silhouette.
The light shelf adds torches, candles, standing and hanging lanterns and street
lamps, all self-glowing three-dimensional objects rather than flat cards, plus
carpets in every block colour, wall paintings and bookshelves.
Middle click (or L2 on the pad) copies the block you are aiming at into the held slot.

## Animals

Fourteen species share the world, and each climate keeps to its own: foxes and wolves prowl
the taiga, pandas and tigers the jungle, deer, rabbits and chickens the plains and forest,
boars the woods, ducks the beaches and eagles the highlands. Fish, turtles and axolotls
fill the oceans, and the desert stays empty. Ducks and eagles take off when spooked, fly
low and come down again. Every species except the fish and the eagle can be the form you
walk around as, chosen on the form picker.

## Feel

Breaking a block throws chips of that block's own texture, footsteps and landings kick up a
little dust, and every action has a short procedurally mixed sound — still no asset files.
The chips ride along in the creature batch, so particles cost nothing extra to draw. Sound
is `SDL_QueueAudio` from six mixed voices and switches itself off if the device has no
output; `sound = off` in the config does the same.

## Controls

See [docs/CONTROLS.md](docs/CONTROLS.md) for the full table — keyboard and the R36S pad
share the same actions, and both are rebindable on the SETTINGS page or in `cutecraft.cfg`.

## Performance notes

The budget is fixed and deliberately small: one shader program, two textures, ~80 draw
calls and ~150k vertices a frame, distance fog instead of a draw-distance wall, and
vertex ambient occlusion baked into the mesh rather than computed per pixel. If a device
struggles, drop `render_scale` to 50 for a half-res upscale before touching anything else.

## Device port

The game only uses ES 2.0 and SDL2 calls that exist on EmuELEC 4.7, and there is no
on-device compiler, so it is cross-compiled for `aarch64-linux-gnu` and installed as a
Ports entry: `make device`, then `sh tools/install-port.sh /run/media/you/<card>`. The
launcher lands in `ports_scripts/cutecraft.sh` with the game in `ports_scripts/cutecraft/`,
and it keeps what it printed in `ports_scripts/cutecraft.log` — read that first when the
port closes without a window. A pad SDL does not know about is still playable: the game
loads any controller database it can find and otherwise drives the joystick raw. Details,
the tuning order and troubleshooting are in [docs/PORT-R36S.md](docs/PORT-R36S.md).

## Layout

```
src/        C11 sources: world gen and meshing, renderer, player and rigs, HUD, input
tools/      headless screenshot helpers, device build and install scripts
docs/       controls and the R36S port guide
PLAN.md     the design document, including why the constraints are what they are
```
