# CuteCraft — voxel creative builder for R36S (RK3326 / Mali-G31 / GLES 2.0)

Status: planning. Nothing implemented yet.

## 1. Target and hard limits

| Item | Value | Consequence |
|---|---|---|
| SoC | RK3326, 4× Cortex-A35 @1.3GHz | Single-threaded sim must fit ~3 ms/frame |
| GPU | Mali-G31 MP2, OpenGL ES 2.0 only | No instancing, no compute, no MSAA, no UBOs. Fill rate ~2.6 Gpix/s |
| RAM | 1 GB shared with OS/ES frontend | Budget: < 120 MB process RSS, < 24 MB VBO memory |
| Panel | 640×480, 4:3 | Design HUD at 640×480, no wide-screen assumptions |
| OS | EmuELEC 4.7, Linux 5.10 | Read-only system; app runs as a "port", libs from the port chroot |

Performance rule from the project instructions (keep GPU usage low), enforced as:
- **1 shader program** for the whole game (world + models + HUD differ only by uniforms).
- **1 texture atlas** for everything (blocks, fox fur, animal coats) + 1 tiny font atlas. Uploaded once at boot, never per frame.
- **No post-processing, no shadows, no bloom.** Depth-based fog only (2 extra ALU ops in the fragment shader).
- **≤ 80 draw calls/frame** (visible chunks after frustum + distance culling, then one batched draw for all animals, then HUD).
- **≤ 150k vertices/frame.**
- VSync on (swap interval 1) plus a 60 fps soft cap; a runtime 30 fps option for the busiest scenes.
- Remeshing is throttled: at most 1 chunk mesh rebuilt per frame, so placing a block never hitches.

## 2. Stack decision

**C11, plain SDL2 + EGL + OpenGL ES 2.0. No other dependencies.**

- SDL2 is already present on EmuELEC (all emulators use it) and gives us the framebuffer window, event queue, and gamepad handling for the R36S joysticks.
- Raw EGL/GLES2 avoids raylib/GLES3 assumptions that break on Mali-G31 blobs.
- Everything is procedural: textures, font, models, terrain. **Zero asset files** — no loading, no missing assets, tiny install.

## 3. Repository layout

```
cutecraft/
  src/
    main.c         boot, main loop (fixed 60 Hz sim + variable render), frame pacing
    gl.c/.h        EGL context, shader compile/link, small VBO/buffer helpers
    mat.c/.h       vec3 / mat4 / frustum planes (header-friendly, no deps)
    input.c/.h     SDL gamepad mapping, dead zones, edge detection, key fallbacks
    atlas.c        procedural 512×512 block/creature atlas (RGBA)
    font.c         procedural 5×7 bitmap font atlas, text-to-quad builder
    world.c/.h     block IDs, chunk storage (lazy uint8 arrays), get/set, dirty flags
    worldgen.c     noise heightmap, soil/stone layers, trees, rock outcrops
    mesher.c       exposed-face mesher with per-face AO → interleaved VBO per chunk
    raycast.c      voxel DDA for the 6 m build reach
    camera.c       first person + third person follow camera, collision-aware
    player.c       AABB physics, walk/jump/fly, hotbar state, fox rig pose
    models.c       box-rig renderer shared by fox + animals (one dynamic VBO, one draw)
    animals.c      spawn, wander/flee state machine, leg/tail animation, respawn
    hud.c          crosshair, hotbar, block name, help + pause overlay, fps
    save.c         world delta + player state, atomic write to SD
    cfg.h          all tunables (sizes, distances, render scale, button map)
  docs/
    CONTROLS.md    gamepad map, in-game help text
    PORT-R36S.md   building and installing on EmuELEC 4.7
  Makefile         `make host`, `make device`, `make headless-check`
```

## 4. Blocks (v1 list)

| ID | Block | Look |
|---|---|---|
| 1–3 | Red, yellow, blue | The three primaries: solid grain plus a faint brick seam so large walls do not read flat |
| 4–6 | Orange, green, violet | The three secondaries, same treatment |
| 7–12 | Red-orange, yellow-orange, yellow-green, blue-green, blue-violet, red-violet | The six tertiaries between them |
| 13 | Grass | Green top, dirt sides, mixed edge |
| 14 | Dirt | Brown speckle |
| 15 | Wood log | Bark sides, growth-ring top/bottom |
| 16 | Wood plank | Board lines, knot |
| 17 | Leaves | Alpha-tested leaf cluster (2nd render pass) |
| 18 | Stone | Cool grey speckle |
| 19 | Cobblestone | Round stones + mortar lines |
| 20 | Slate | Dark grey, banded |
| 21 | Sand | Fine pale grain, beaches around the pond |
| 22 | Water | Translucent blue, meshed as surfaces only (top faces where air is above) |

All twelve colours of the artist's wheel ship, not one per family: the hotbar is nine
natural blocks plus the whole wheel, in wheel order.

Tiles are painted by 20-line C routines with a seeded hash-noise — pixel-art look, no mipmaps (cheapest and correct at this scale). They live in a 16×16 grid of 32px slots inside one 512×512 RGBA atlas: the block faces above, the colour wheel with its grey family and concrete, the fox and animal pelts, sky gradients, sun, moon and stars. Text draws from a second, separate 128×64 RGBA texture holding the 5×7 font as white pixels with alpha coverage.

So **two textures and one shader program** serve the whole frame. Terrain sampling uses NEAREST; the sky pass briefly switches the same atlas to LINEAR so its 32px gradient ramps smoothly instead of banding, then switches back before the chunks draw.

## 4b. Confirmed extras (all in v1)

- **Save / load.** Delta format written as a checksummed binary file (CCSV): only the voxels the player changed, plus player state, hotbar, seed, time of day, and world preset. A CRC32 over the whole file catches truncation and bit rot, and the atomic write (temp file + rename) means an interrupted save can never destroy the previous one. Save from the pause menu and on quit.
- **Day / night cycle.** A slow sun curve (default ~6 min full cycle) driving light level, sky gradient, fog colour, and a sun/moon billboard. Two uniforms and two extra quads — no extra passes.
- **Water.** Pond and sand shoreline in worldgen, translucent surface pass with depth writes off, gentle uv drift for a current look. Non-solid: you sink slowly and can jump out near the surface; no drowning damage.
- **Sound.** Done. No files and no decoder: one recipe per effect (square oscillator, filtered noise, or both) mixed live into 256-sample blocks from a pool of six voices and handed to `SDL_QueueAudio`. Effects are break, place, footfall, jump, landing, view toggle, menu move, menu select and flight toggle; the older effect of a kind is dropped so a fast dig cannot buzz. Silently inert when the device has no output — verified here by rendering each effect offline and checking its peak and RMS.
- **Block-break particles.** Done. Up to 96 tiny cubes textured from the broken block's own tile and tinted by that face's shade, with gravity, a bounce and terrain response, plus two or three dust puffs under the fox's paws when it walks, lands or jumps. They share the creature batch, so the whole herd plus every chip is still one draw call.


## 5. World

- Every world is a fixed 80 blocks tall; the footprint is **chosen at world creation** (title screen or `--world`) and stored in the save header. Small, medium and large are held whole in memory; custom dials any footprint the device can hold; experimental streams a 10000 × 10000 plane as far as the player walks and never holds it all:

| Preset | Dimensions | Chunks | Raw storage | View radius |
|---|---|---|---|---|
| Small | 96 × 96 × 80 | 36 | 0.7 MB | 72 m |
| Medium (default) | 128 × 128 × 80 | 64 | 1.3 MB | 96 m |
| Large | 192 × 192 × 80 | 144 | 2.9 MB | 80 m |
| Custom | your own | varies | varies | 96 m |
| Experimental | 10000 × 10000 × 80 | streamed | streamed | 96 m |

  Everything (chunk grid, mesh extents, water level, spawn search) is derived from runtime dimensions, never hard-coded.

- Chosen default for the device: Medium, because it is the balance point between build area and mesh memory.
- Chunk = mesh = draw call. Mesh data: 12 bytes/vertex (`3×i16` chunk-local position, `2×i16` atlas UV, packed `u8` AO + face shade), `u16` indices.
- Culling: per-chunk sphere-vs-frustum, plus distance cull at the view radius, plus per-face back-face culling. Fog covers the pop.
- Worldgen (seeded): smooth value-noise hills cut into biomes — ocean, beach, desert, savanna, plains, forest, jungle, taiga and rocky highlands — by temperature and humidity fields. Each biome picks its own surface (sand, snow, stone or grass), subsurface, trees and signature flora (cactus in the desert, bamboo in the jungle, spruce under snow), plus its own animal bag.
- Walls at world border are solid to bedrock so you cannot fall out; falling out of the world is impossible by design.

## 6. Player forms

- Rig of ~10 oriented boxes (body, chest, head, snout, 2 ears, tail in 2 segments, 4 legs) drawn by the shared box-rig renderer — same shader, same atlas, tinted per part.
- Poses: idle breathing, walk/run with diagonal leg gait + tail sway, jump/fly streak, land squash. All sinusoidal, no keyframes.
- Physics: swept AABB vs voxels, 0.6 × 1.6 m, gravity, step-up 0.55 m, coyote time, no drowning, no damage (creative).
- Creative mechanics: fly toggle with up/down and smooth vertical speed, walk/run, 6 m reach, break + place with face-aware placement, block highlight wireframe, 12-slot hotbar.
- **1st person**: no body drawn, tiny bob on the view, FOV 70°.
- **3rd person**: orbit camera 3.2 m behind and 1.4 m above, shoulder-offset, camera pulls in when it collides with terrain, head tracking. Toggle is instant with a 200 ms ease.

## 7. Animals

- 12 species, all box-rigs: rabbit, chicken, deer, fox, boar, wolf and panda on the ground; duck and eagle that take off and fly low when spooked; fish, turtle and axolotl that swim the lakes.
- Up to 10 alive at once, spawned on grass chunks away from the player (swimmers in lake columns); despawn below the view radius and respawn ahead so the world feels populated without cost.
- AI per animal, no pathfinding: idle → wander → graze/peck → alert → flee from the player inside 6 m; birds climb, cruise and land instead; swimmers hold a depth under the surface and steer away from shores. Edge detection so they do not walk off cliffs, simple turn-to-face, legs animate off the same routine as the player.
- Animals cannot be hurt in v1 (creative, peaceful) — they scatter instead.

## 8. Controls (R36S, remappable table in `cfg.h`)

| Input | Action |
|---|---|
| Left stick | Move |
| Right stick | Look |
| D-pad ←/→ (↑/↓ too) | Cycle hotbar block |
| A | Jump, hold to rise when flying |
| B | Sneak; descend when flying |
| X | Toggle fly |
| L1 | Place block |
| R1 | Break block |
| L2 | Pick the aimed block; inventory: tab back |
| R2 | Use: swing the aimed door or gate; inventory: tab forward |
| SELECT | Toggle 1st / 3rd person |
| START | Pause + save |
| L3 stick click | Help overlay |
| Keyboard/mouse | Same actions, for host development |

## 9. Rendering loop and budget

- Fixed 60 Hz simulation, render every frame, `eglSwapBuffers` with interval 1.
- Pass 1: opaque chunk meshes. Pass 2: alpha-tested leaves + animals. Pass 3: HUD quads at 640×480 in an ortho projection.
- HUD redraws its vertex buffer only when the hotbar text changes, not every frame.
- `render_scale` option: 1.0 native, or 0.5 rendering into an FBO upscaled by a fullscreen quad — a one-flag escape hatch if the device struggles.

## 10. How it gets verified here (no device on this machine)

1. **Host build** with SDL2 + Mesa EGL, running headless (`EGL_PLATFORM=surfaceless`, software rasterizer) — this is slow but produces real frames, so screenshots prove the atlas, worldgen, meshing, HUD, and cameras.
2. Deterministic seed + scripted actions (move, break, place, camera toggle) driven from a test harness → screenshot diff at each milestone.
3. `-fsanitize=address,undefined` clean run; long-run memory growth check to protect the 1 GB budget.
4. **Device build** with an `aarch64-linux-gnu` cross toolchain, compiled against stub EGL/GLES2 headers and linked at runtime to the Mali blob. This compiles and links cleanly here; on-device frame rate can only be measured by you.

## 11. Milestones

- **M0 Skeleton** — done. Window, EGL/GLES2 context, gamepad enumeration, 60 Hz loop, Makefile.
- **M1 Renderer core** — done. One shader, procedural atlas and font, chunk meshing with baked AO, fog, verified by headless screenshots.
- **M2 World** — done. Storage, worldgen, meshing, frustum and distance culling, DDA raycast, break and place, highlight, streaming across all three presets.
- **M3 Player** — done. Fox rig, AABB physics, creative flight, 1st/3rd person toggle.
- **M4 Animals** — done. Twelve species from the shared box rigs - walkers, birds that fly and swimmers - with rate-limited spawn and despawn, wander/graze/flee, interpolated animation, one draw call for the whole herd.
- **M5 UI + persistence** — done. Crosshair, 21-slot hotbar, block labels and fps, title and new-world screens, pause menu and help overlay, save/load round trip, block-break chips, footstep dust and the procedural sound effects.
- **M5b follow-up** — the target outline is drawn without a depth test, so an edge can streak across the screen when the aimed voxel is right at the camera; it is skipped inside 1.2 blocks of the eye, and normal aiming (a face you can see) draws a clean cube.
- **M6 Port** — scripts and docs are in (`make device`, `tools/install-port.sh`), measured on no hardware yet.

## 12. Decisions taken

1. **Deployment:** cross-compiled `aarch64` binary plus an EmuELEC port package — launcher script, save directory, install notes. The device is not attached to this machine, so on-device frame rate is the one number only you can confirm.
2. **World size:** small, medium, large, custom and experimental presets all exist and are chosen at world creation (see §5), recorded in the save header; the experimental preset streams and is never held whole.
3. **Extras:** save/load, day/night, water with pond and beaches, synthesized sound effects, and break particles — all in v1 (§4b).
4. **Visual default:** native 640×480 with baked per-vertex ambient occlusion and exponential fog; half-res upscale stays available as a one-flag fallback.

## 13. Device build reality

EmuELEC 4.7 ships no compiler and a read-only system image, so the port is produced here:

- EmuELEC already ships the SDL2 its emulators use, so the game links against that rather than bundling its own — which means the source must stay inside the SDL 2.0.9 API surface, since the headers used are the desktop's but the library is the console's.
- The Mali blob's `libEGL` / `libGLESv2` are not on this machine, so the device link is done against generated **stub libraries** exposing exactly the entry points we call; at run time the loader binds to the real Mali driver on the console.
- Video driver is chosen by environment (`SDL_VIDEODRIVER=kmsdrm|x11|fbcon`) in the launcher, with auto-detection, because EmuELEC frontends differ by image build.
- `tools/build-device.sh` compiles for `aarch64-linux-gnu`, generates the stubs from the symbols the objects actually reference, and assembles the `roms/ports/cutecraft/` folder; `tools/install-port.sh` copies it to a mounted SD card or pushes it over ssh. The stubs are link-time only and are never shipped.

What that leaves unproven is hardware itself: the stub SONAMEs, `SDL_VIDEODRIVER` and the gamepad mapping are EmuELEC conventions rather than measurements, so the first boot is a checklist, not a formality — see `docs/PORT-R36S.md`.

## 14. Block library and inventory expansion (in progress)

A creative-mode rebuild requested after the animal roster: a 10-slot hotbar fed by a
full inventory, and a block library large enough to need it. Work proceeds in the
priority order below, one commit per feature; this list is the source of truth for
what is done and what is left.

Decisions taken for this workstream:

- **Lighting is decorative.** Torches, lanterns and lamps draw at full brightness from
  the baked vertex light (the mesher already bakes AO per vertex, so emit is just a
  higher light value) and cast no dynamic light. No light propagation, no shader change.
- **Furniture is deferred.** Tables, chairs, sofas, beds, cabinets, counters and shelves
  are not in this round. When they return they will be single-voxel prop rigs drawn by
  the animal box-rig renderer, solid or walk-through per definition; a bed may span two
  voxels then. Not forgotten, just sequenced after the building set.
- **Shapes are real geometry where it reads.** `CROSS` (plants), `SLAB` (bottom half),
  `PANE` (thin glass panel), `STAIR` (three-quarter step) and `FENCE` (post and rails)
  get mesher geometry; orientation for panes and stairs is derived from neighbouring
  blocks at mesh time so no orientation bit has to be stored in the voxel or the save.
  Pillars, columns, walls and roof blocks are full cubes with their own painted tiles.
- **The block table stays the single source of truth.** `BlockInfo` grows `category`,
  `shape`, `blend` (transparent pass), `emit` (self-lit) and `place_on` (ground rule);
  the inventory and categories populate themselves from the table, so adding a
  block never touches UI code.

Phases:

1. [x] plan written (this section)
2. [x] 10-slot hotbar: keys 1-0, wheel scroll, always visible, saves migrate
3. [x] block groundwork: `BlockInfo` fields + mesher shapes + blend pass + emit + collision
4. [x] inventory screen: keybind I / X, auto-populated, assign and rearrange hotbar slots
5. [x] categories and search inside the inventory
6. [x] white, black, light gray, dark gray blocks and concrete
7. [x] six wood types: oak, birch, spruce, jungle, acacia, dark oak (log, planks, slab, stair, fence)
8. [x] glass: clear, panes, white and black stained, colour variations
9. [x] vegetation: short/tall grass, small/tall flowers, ferns, bushes, mushrooms, small plants, vines, leaf blocks, flower pots — non-solid, placed on ground
10. [x] materials: sandstone, red sandstone, terracotta, concrete, marble, polished stone, mossy stone, mossy bricks, cracked stone bricks, snow, clay
11. [x] shapes and architecture: stairs, half slabs, stone walls, fences, fence gates, pillars, columns (roof blocks skipped by owner)
12. [x] lighting and decoration: torches, lanterns, hanging lanterns, candles, street lamps, carpets, paintings, bookshelves
13. [x] block picker: middle mouse / L2 copies the aimed block into the selected slot
14. [x] docs, README and `make check` green
