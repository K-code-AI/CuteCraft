# Controls

Every action exists on both input devices. The pad is what the R36S actually has; the
keyboard is for building and testing on a desktop. The device build ignores the physical
keyboard entirely: the R36S kernel mirrors some face buttons as key events, and a
mirrored `x` would quit the game the moment the pad's X opened the inventory. The only
keyboard on the R36S is the on-screen one, which is driven by pad actions and so is
unaffected.

## Actions

| Action | Keyboard | Mouse | R36S pad |
| --- | --- | --- | --- |
| Walk forward / back | `W` `S` or `↑` `↓` | — | Left stick |
| Strafe | `A` `D` or `←` `→` | — | Left stick |
| Jump, or rise while flying | `Space` | — | `A` |
| Toggle sneak; or sink while flying | `Left Shift` | — | `B` |
| Break block | `E` | Left click | `R1` |
| Place block | `Q` | Right click | `L1` |
| Copy aimed block | — | Middle click | `L2` |
| Toggle creative flight | `F` | — | `Y` |
| Switch 1st / 3rd person | `C` | — | `Select` |
| Previous / next block | `Z` `V` | Wheel | D-pad left / right |
| Jump to a hotbar slot | `1`–`9`, `0` | — | — |
| Open the inventory | `I` | — | `X` |
| Flip the inventory tab | `[` `]` | — | `L2` / `R2` |
| Menu, save and quit | `Esc` | — | `Start` |
| Help overlay | `H` | — | Left stick click |
| Grab or release the mouse | `Tab` | Left click grabs | — |
| Quit immediately | `X` | — | — |

The place key doubles as a use key: aimed at a gate or a door it swings them open
or shut instead of placing a block, and breaking one half of a door takes the other
with it.

The hotbar holds ten slots. Everything else lives in the inventory, opened with `I` (or
whatever you bind INVENTORY to on the pad): category tabs across the top and the hotbar
as one extra row, so the D-pad can assign a block to a slot or swap two slots without a
mouse. On the pad, L1 and R1 step the selected hotbar slot; the category tabs turn on the
L2 and R2 triggers alone (`[` and `]` on a keyboard) - the D-pad and stick move the
cursor but can never change the tab. `A` assigns or swaps and `B` closes.

Looking around is the right stick on the pad and the mouse on desktop, once the mouse is
grabbed with `Tab` or a left click. D-pad left and right are the hotbar by default; set
`dpad_look = true` in the config to use the D-pad for looking instead, which some players
prefer on a small screen.

Sneaking is a mode, not a hold: one press of `B` crouches and the next stands back up, so
the thumb that crouches is free to steer. Set SNEAK to HOLD on the SETTINGS page (or
`sneak_hold = 1` in `cutecraft.cfg`) to make it a hold instead - crouch only while the
button is down. Jumping also stands you up. While crouched the HUD
shows a small crouched figure in the top-right corner, and while flying a wing appears
beside it. While flying the sink button is read as a hold, because flight already frees the
other thumb for the stick. The dig and build buttons sit on the shoulders, where the index
fingers rest, leaving the thumbs to walk and look.

A pad SDL has no mapping for is not lost. The game loads a `gamecontrollerdb.txt` from
beside its own binary, the working directory, `/usr/config/SDL-GameControllerDB/` and
`/storage/roms/ports/PortMaster/`, and if the device is still unmapped it reads the joystick
directly in the plain Linux button order — `A B X Y`, `LB RB`, `Select Start`, stick clicks,
dpad as hat or buttons. That covers the R36S `play_joystick` and most desktop pads with
nothing to install. One wrinkle: the R36S shell prints its face buttons the other way round
to the numbers its kernel reports, so on that pad the game trades `X` and `Y` back and the
labels you see in the game match the labels on the shell. `--verbose` prints which pad was
found and how it was reached.

## Menus

The title screen, the NEW WORLD screen and the pause menu work the same way on both
devices — no mouse needed:

| | Keyboard | R36S pad |
| --- | --- | --- |
| Move cursor | `↑` `↓` or `W` `S` | D-pad up / down or left stick |
| Change value (size, seed) | `←` `→` or `A` `D` | D-pad left / right or left stick |
| Confirm | `Enter` or `Space` | `A` |
| Back | `Esc` or `Shift` | `B` |
| Help overlay | `H` | Left stick click |

Every list steps one row per tap and keeps scrolling while the direction is held, and
the dpad and the stick collapse to a single direction, so the two reporting at once can
never skip a row. The form carousel listens to left / right only; up / down never turns
it.

The title offers CONTINUE LAST PLAYED, LOAD WORLD, NEW WORLD and SETTINGS; the first
two are dimmed until a save exists and the cursor then starts on NEW WORLD.
CONTINUE LAST PLAYED jumps into the newest save, LOAD WORLD lists every saved world
newest first and passes the chosen one on, and both go through a form picker: a
carousel of the playable forms - every species in the world except the fish and the
eagle - with a turning 3D preview of the one selected. Left / right
turns the selection - tap for one form at a time, hold to spin through them - and `A`
puts it on. The form is a session choice - it is never written to the save, and every
form keeps the same camera and eye height.

NEW WORLD is a page of rows - NAME, SIZE and SEED, with CREATE at the bottom to build
the world. SIZE cycles the presets - small, medium, large, custom and experimental -
and CUSTOM adds a SIDES row to dial the footprint in chunk steps, up to 512 blocks a
side; every world is 80 tall, so height is never a row. Confirming NAME opens an
on-screen keyboard (move the lit token with the d-pad, `A` / `Enter` types it, the last
row holds SPACE, DEL and DONE). The save stores the name and the title shows it beside
the preset and seed. Saves live in a `saves` directory next to `cutecraft.cfg`, one
checksummed binary file per world (`.sav`) named after it; the old text-format saves
are rejected by design.

In the world, `Esc` / `Start` opens the pause menu with RESUME, SAVE, HELP, SETTINGS
and QUIT. QUIT asks whether to return to the title screen or close the game - both save
first, and closing the window saves too. The world also autosaves every 90 seconds of
play (`autosave` in `cutecraft.cfg`, in seconds, `0` disables).

## Settings page

SETTINGS sits under the title and in the pause menu, and everything in `cutecraft.cfg`
is editable on it - the handheld has no text editor, so the page is the only place to
change them. The top level is MAX ANIMALS (0 to 50), ANIMAL FLEE, SNEAK (toggle or hold
crouching), then a door into each group - INPUT (look sensitivity, dead zones, invert,
swap sticks, d-pad look), CAMERA (field of view, third-person distance and height),
VIDEO (fps cap, render scale, view distance, fps counter), AUDIO (sound, volume) and
TIME (day / night, day length, autosave) - plus KEYBINDS and BACK. Left / right steps
dials, flips toggles and cycles the flee policy; holding a dial keeps it running.
KEYBINDS opens all thirteen rebindable actions: `A` starts a capture and the next button or
key you press becomes the new binding (`START` cancels, `B` goes back). Every change is
written to `cutecraft.cfg` at once, so the page and the file never disagree. Each row
draws its bindings as glyphs - discs for the face and stick buttons, pills for select and
start, bars for the bumpers, a lit cross for the D-pad, framed keycaps for keys - so the
pad's `X` and the keyboard's `X` can never be read as the same thing. SELECT over a row
clears its pad binding and Backspace clears its keyboard binding; inside a capture SELECT
binds as usual.

## Rebinding

Run `cutecraft --make-config` to write a starting `cutecraft.cfg`, then edit it - or use the
SETTINGS page above, which writes the same file. Actions
take a key name or character and up to two pad buttons:

```ini
action_break = e, x
action_place = q, l1
look_sens_x = 2.6
deadzone_move = 0.22
```

Pad buttons are named `a b x y select start l3 r3 l1 r1 dpad_up dpad_down dpad_left
dpad_right none`.

## Other settings

| Key | Meaning |
| --- | --- |
| `look_sens_x`, `look_sens_y` | Look speed at full stick deflection |
| `deadzone_move`, `deadzone_look` | Stick deadzones, 0–1 |
| `invert_x`, `invert_y` | Invert an look axis |
| `swap_sticks` | Swap movement and look sticks |
| `dpad_look` | Use the D-pad to look instead of changing blocks |
| `sneak_hold` | 1 makes crouch a hold instead of a toggle |
| `animals` | Herd limit, 0 to 50 |
| `fov` | Field of view in degrees |
| `third_dist`, `third_height` | Where the third-person camera sits behind the fox |
| `world` | `small`, `medium`, `large`, `custom` or `experimental` |
| `seed` | Terrain seed |
| `fps_cap` | 0 leaves it uncapped; the device default is 60 |
| `render_scale` | 100 is native 640×480, 50 renders half-res and upscales |
| `view_distance` | Chunk draw distance override |
| `day_night`, `day_length` | Cycle on/off and how long a full day lasts in seconds |
| `sound`, `volume` | Procedural sound effects on/off and level |

Unknown keys are ignored and a bad value falls back to the default, so an edited config
can never stop the game from starting.
