/* Probe: does a step ahead lift the feet, and how? Built by hand against the
 * host objects, never by the Makefile:
 *   cc -O1 -g -Isrc tools/stepcheck.c $(ls build/host/*.o | grep -v main.o) \
 *      -o build/stepcheck $(pkg-config --cflags --libs sdl2 egl glesv2) -lm
 *
 * The old step-up snapped the feet up a flat 1.02 for any obstruction, which
 * read as a teleport and overshot half-block tops by half a block. Half-block
 * steps (a slab top, a stair's open half, the ledge behind a stair's rise)
 * must lift smoothly at STEP_LIFT_SPEED in every case; a full-block step obeys
 * `auto_jump`: on, it hops; off, the wall stays a wall. */
#include "cfg.h"
#include "input.h"
#include "player.h"
#include "util.h"
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define FLOOR_Y 10   /* stone fills y=10, so its top surface is 11.0 */
#define STEP_LIFT 3.0f /* mirrors player.c; the bound below is one dt of this */

typedef struct {
  float max_dy, min_dy;
  float max_y;
  bool saw_hop;
  int frames_on_step;
} Trace;

static void walk(Player *p, World *w, float move_x, int frames, Trace *tr) {
  for (int f = 0; f < frames; ++f) {
    float y0 = p->pos.y;
    Intent in;
    memset(&in, 0, sizeof in);
    in.dt = 1.0f / 60.0f;
    in.move_x = move_x;
    player_update(p, w, &in, in.dt);
    float dy = p->pos.y - y0;
    if (dy > tr->max_dy) tr->max_dy = dy;
    if (dy < tr->min_dy) tr->min_dy = dy;
    if (p->pos.y > tr->max_y) tr->max_y = p->pos.y;
    if (p->vel.y > 5.0f) tr->saw_hop = true;
    /* a frame whose feet sit a little above where they were is a frame spent
     * climbing, not snapping */
    if (p->pos.y > y0 + 0.001f && p->pos.y < y0 + 0.49f) tr->frames_on_step++;
  }
}

static void flat_stage(World *w) {
  /* a flat stone pad to test on, air above it, over whatever terrain there was */
  for (int z = 2; z <= 9; ++z)
    for (int x = 2; x <= 21; ++x) {
      world_set(w, x, FLOOR_Y, z, BLK_STONE);
      for (int y = FLOOR_Y + 1; y <= FLOOR_Y + 4; ++y) world_set(w, x, y, z, BLK_AIR);
    }
}

static Player on_pad(World *w, float x, float z) {
  Player p;
  player_init(&p, w);
  p.pos = v3(x, (float)FLOOR_Y + 1.0f, z);
  p.vel = v3(0, 0, 0);
  p.yaw = 0.0f; /* move_x = +1 walks +x, -1 walks -x */
  p.on_ground = true;
  p.lift_to = -1.0f;
  return p;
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
  flat_stage(w);

  int bad = 0;
  Trace tr;

  if (!cfg.auto_jump) {
    printf("FAIL auto_jump defaults to off\n");
    bad++;
  }

  /* --- a slab shelf: half a block up, lifted smoothly, never snapped. The
   * shelf runs to the pad edge so the feet stay on top of it once lifted. --- */
  for (int z = 2; z <= 9; ++z)
    for (int x = 10; x <= 21; ++x) world_set(w, x, FLOOR_Y + 1, z, BLK_STONE_SLAB);
  memset(&tr, 0, sizeof tr);
  tr.max_dy = -1e9f;
  Player p = on_pad(w, 6.0f, 5.0f);
  walk(&p, w, 1.0f, 150, &tr);
  if (fabsf(p.pos.y - 11.5f) > 0.02f) {
    printf("FAIL slab: feet ended at %.2f, want 11.50\n", p.pos.y);
    bad++;
  }
  if (tr.max_dy > STEP_LIFT / 60.0f + 0.002f) {
    printf("FAIL slab: feet moved %.3f in one frame, a snap not a lift\n", tr.max_dy);
    bad++;
  }
  if (tr.frames_on_step < 5) {
    printf("FAIL slab: only %d frames spent climbing, the lift is too fast\n",
           tr.frames_on_step);
    bad++;
  }

  /* --- a full cube shelf with auto_jump on: a hop, an arc, then the top --- */
  for (int z = 2; z <= 9; ++z)
    for (int x = 10; x <= 21; ++x) world_set(w, x, FLOOR_Y + 1, z, BLK_STONE);
  memset(&tr, 0, sizeof tr);
  tr.max_dy = -1e9f;
  p = on_pad(w, 6.0f, 5.0f);
  walk(&p, w, 1.0f, 150, &tr);
  if (!tr.saw_hop) {
    printf("FAIL cube on: no hop impulse, the step did nothing\n");
    bad++;
  }
  if (fabsf(p.pos.y - 12.0f) > 0.02f) {
    printf("FAIL cube on: feet ended at %.2f, want 12.00\n", p.pos.y);
    bad++;
  }
  if (tr.max_y < 11.5f) {
    printf("FAIL cube on: never left the ground, max y %.2f\n", tr.max_y);
    bad++;
  }

  /* --- a full cube row with auto_jump off: a wall, full stop --- */
  cfg.auto_jump = false;
  memset(&tr, 0, sizeof tr);
  p = on_pad(w, 6.0f, 5.0f);
  walk(&p, w, 1.0f, 150, &tr);
  if (fabsf(p.pos.y - 11.0f) > 0.02f) {
    printf("FAIL cube off: feet ended at %.2f, want 11.00\n", p.pos.y);
    bad++;
  }
  if (p.pos.x > 10.0f - P_HALF_W + 0.05f) {
    printf("FAIL cube off: walked into the cube, x %.2f\n", p.pos.x);
    bad++;
  }
  cfg.auto_jump = true;

  /* --- a stairway: the open half lifts, then the rise lifts again onto a
   * plateau that runs to the pad edge --- */
  for (int z = 2; z <= 9; ++z) {
    for (int x = 11; x <= 21; ++x) world_set(w, x, FLOOR_Y + 1, z, BLK_AIR);
    world_set(w, 10, FLOOR_Y + 1, z, BLK_OAK_STAIR);
    for (int x = 2; x <= 9; ++x) world_set(w, x, FLOOR_Y + 1, z, BLK_STONE);
  }
  memset(&tr, 0, sizeof tr);
  tr.max_dy = -1e9f;
  p = on_pad(w, 14.0f, 5.0f);
  walk(&p, w, -1.0f, 150, &tr);
  if (fabsf(p.pos.y - 12.0f) > 0.02f) {
    printf("FAIL stair: feet ended at %.2f, want 12.00\n", p.pos.y);
    bad++;
  }
  if (tr.max_dy > STEP_LIFT / 60.0f + 0.002f) {
    printf("FAIL stair: feet moved %.3f in one frame, a snap not a lift\n", tr.max_dy);
    bad++;
  }
  if (tr.frames_on_step < 8) {
    printf("FAIL stair: only %d frames spent climbing\n", tr.frames_on_step);
    bad++;
  }

  printf(bad ? "%d FAILURES\n" : "stepcheck OK\n", bad);
  world_free(w);
  return bad ? 1 : 0;
}