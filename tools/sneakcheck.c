/* Probe: is crouching a mode you switch into, on every device? Built by hand against
 * the host objects, never by the Makefile:
 *   cc -O1 -g -Isrc tools/sneakcheck.c $(ls build/host/*.o | grep -v main.o) \
 *      -o build/sneakcheck $(pkg-config --cflags --libs sdl2 egl glesv2) -lm
 *
 * Crouching used to mean holding the button down, which on the handheld is the same
 * thumb that steers. It is a toggle now, so the thing to pin down is the edges: one
 * press settles down, the next stands up, nothing drifts back on its own.
 */
#include "cfg.h"
#include "input.h"
#include "player.h"
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static void step_buttons(Player *p, World *w, bool sneak_down, bool sneak_edge, bool jump_down,
                         float move_z, int frames);

static void step(Player *p, World *w, bool sneak_down, bool sneak_edge, float move_z, int frames) {
  step_buttons(p, w, sneak_down, sneak_edge, false, move_z, frames);
}

static void step_buttons(Player *p, World *w, bool sneak_down, bool sneak_edge, bool jump_down,
                         float move_z, int frames) {
  for (int f = 0; f < frames; ++f) {
    Intent in;
    memset(&in, 0, sizeof in);
    in.dt = 1.0f / 60.0f;
    in.move_z = move_z;
    in.act[ACT_SNEAK] = sneak_down;
    in.press[ACT_SNEAK] = sneak_edge && f == 0; /* a press lasts exactly one frame */
    in.act[ACT_JUMP] = jump_down;
    player_update(p, w, &in, in.dt);
  }
}

int main(void) {
  cfg_defaults(&cfg);
  World *w = calloc(1, sizeof(*w));
  if (!world_init(w, WP_SMALL, 20231218u)) {
    printf("world_init failed\n");
    return 1;
  }
  for (int tz = 0; tz < w->gz; ++tz)
    for (int tx = 0; tx < w->gx; ++tx) world_generate_chunk(w, tx, tz);

  int bad = 0;
  Player p;

  /* --- one press, then a hand off the button --- */
  player_init(&p, w);
  step(&p, w, false, true, 0.0f, 1);
  if (!p.sneak) { printf("FAIL one press did not crouch\n"); bad++; }
  step(&p, w, false, false, 0.0f, 60);
  if (!p.sneak) { printf("FAIL crouch let go by itself after a second\n"); bad++; }
  step(&p, w, false, true, 0.0f, 1);
  if (p.sneak) { printf("FAIL second press did not stand back up\n"); bad++; }
  step(&p, w, false, false, 0.0f, 60);
  if (p.sneak) { printf("FAIL stood back up again on its own\n"); bad++; }

  /* --- holding the button for a walk does not latch a second crouch --- */
  player_init(&p, w);
  float far = 0.0f, near = 0.0f;
  step(&p, w, false, true, 0.0f, 1); /* press once: down */
  {
    vec3 from = p.pos;
    step(&p, w, true, false, 1.0f, 60); /* held down while walking forward */
    near = sqrtf((p.pos.x - from.x) * (p.pos.x - from.x) + (p.pos.z - from.z) * (p.pos.z - from.z));
    if (!p.sneak) { printf("FAIL walking with the button held stopped sneaking\n"); bad++; }
  }
  player_init(&p, w);
  {
    vec3 from = p.pos;
    step(&p, w, false, false, 1.0f, 60);
    far = sqrtf((p.pos.x - from.x) * (p.pos.x - from.x) + (p.pos.z - from.z) * (p.pos.z - from.z));
  }
  printf("  one second of walking: %.2f blocks standing, %.2f blocks crouched\n", far, near);
  if (!(near > 0.0f && near < far)) { printf("FAIL crouching does not slow you down\n"); bad++; }

  /* --- in the air the same button means down, and latches nothing --- */
  player_init(&p, w);
  p.flying = true;
  p.pos.y += 8.0f; /* clear of the floor: a body pressed into the ground has vy zeroed by
                    * collision, which would look exactly like a button that does nothing */
  p.on_ground = false;
  p.vel.y = 0.0f;
  step(&p, w, true, true, 0.0f, 20); /* press and hold: descend */
  if (p.sneak) { printf("FAIL flying latched a crouch\n"); bad++; }
  if (!(p.vel.y < -0.1f)) { printf("FAIL holding sneak in flight does not sink: vy %.2f\n", p.vel.y); bad++; }
  printf("  flying, sneak held: vy %.2f, sneak flag %d\n", p.vel.y, p.sneak ? 1 : 0);

  /* --- and the ascend button still works while the crouch button is free --- */
  p.vel.y = 0.0f;
  step_buttons(&p, w, false, false, true, 0.0f, 12); /* held, not tapped */
  if (!(p.vel.y > 0.5f)) { printf("FAIL holding jump in flight does not rise: vy %.2f\n", p.vel.y); bad++; }
  printf("  flying, jump held: vy %.2f\n", p.vel.y);

  printf(bad ? "sneak checks FAILED\n" : "all sneak checks passed\n");
  return bad != 0;
}
