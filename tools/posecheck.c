/* Throwaway probe: does the model face where the player is looking, and does it
 * only turn when it walks? Both are things a screenshot answers badly - one is a
 * few centimetres of nose and the other is a difference of one frame - so the
 * numbers get asked directly. Built by hand against the host objects:
 *   cc -O1 -g -Isrc tools/posecheck.c $(ls build/host/*.o | grep -v main.o) \
 *      -o build/posecheck $(pkg-config --cflags --libs sdl2 egl glesv2) -lm
 */
#include "atlas.h"
#include "cfg.h"
#include "player.h"
#include "rigs.h"
#include "world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The fox rig's nose, in the rig's own coordinates: the black box out in front of
 * the head. Box order out of rig_animal is fixed, so finding it once and then
 * following the same index across poses is enough. */
static int find_nose(const BoxInst *b, int n) {
  int best = -1;
  float best_d = 1e9f;
  for (int i = 0; i < n; ++i) {
    if (b[i].tile != TL_FUR_BLACK) continue;
    float dx = b[i].x - 0.0f, dy = b[i].y - 0.595f, dz = b[i].z - (-0.53f);
    float d = dx * dx + dy * dy + dz * dz;
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

static int head_pitch_check(void) {
  BoxInst flat[RIG_MAX_BOXES], up[RIG_MAX_BOXES], down[RIG_MAX_BOXES];
  vec3 at = v3(0.0f, 0.0f, 0.0f); /* authored rig space, so the nose is where the rig says */
  int nf = rig_animal(flat, RIG_MAX_BOXES, SPECIES_FOX, at, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
  int nu = rig_animal(up, RIG_MAX_BOXES, SPECIES_FOX, at, 0.0f, 0.0f, 0.0f, 0.6f, 1.0f);
  int nd = rig_animal(down, RIG_MAX_BOXES, SPECIES_FOX, at, 0.0f, 0.0f, 0.0f, -0.6f, 1.0f);
  int i = find_nose(flat, nf);
  if (i < 0 || nu != nf || nd != nf) {
    printf("FAIL rig: could not follow the nose across poses (%d boxes)\n", nf);
    return 1;
  }
  printf("nose y: level %.3f  pitch +0.6 %.3f  pitch -0.6 %.3f\n", flat[i].y, up[i].y, down[i].y);
  int ok = up[i].y > flat[i].y + 0.02f && down[i].y < flat[i].y - 0.02f;
  printf("%s a positive head pitch tips the nose up\n", ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}

static int body_yaw_check(World *w) {
  Player p;
  player_init(&p, w);
  p.third_person = true;
  Intent in;
  memset(&in, 0, sizeof(in));
  in.dt = 1.0f / 60.0f;
  in.hotbar_pick = -1;

  /* Swing the camera a quarter turn with the feet parked. The model may hold. */
  float yaw_before = p.yaw, body_before = p.body_yaw;
  in.look_x = 0.7f;
  player_update(&p, w, &in, in.dt);
  float held = fabsf(p.body_yaw - body_before);
  printf("camera turned %.2f rad while standing: model moved %.4f rad (yaw %.2f -> %.2f)\n",
         0.7f, held, yaw_before, p.yaw);
  int still_ok = held < 1e-4f;
  printf("%s standing still keeps the model's heading\n", still_ok ? "PASS" : "FAIL");

  /* Now walk: the model has a reason to face where the crosshair points. */
  in.look_x = 0.0f;
  in.move_z = 1.0f;
  for (int i = 0; i < 40; ++i) player_update(&p, w, &in, in.dt);
  float gap = fabsf(p.yaw - p.body_yaw);
  while (gap > 3.14159265f) gap = fabsf(gap - 6.2831853f);
  printf("after walking: yaw %.2f, body %.2f, gap %.3f rad\n", p.yaw, p.body_yaw, gap);
  int walk_ok = gap < 0.05f;
  printf("%s walking turns the model to the crosshair\n", walk_ok ? "PASS" : "FAIL");

  /* First person: nobody can see the body, so it keeps following the eye exactly. */
  p.third_person = false;
  in.move_z = 0.0f;
  in.look_x = 0.9f;
  player_update(&p, w, &in, in.dt);
  int first_ok = fabsf(p.yaw - p.body_yaw) < 1e-5f;
  printf("%s first person leaves the model glued to the camera (gap %.5f)\n",
         first_ok ? "PASS" : "FAIL", fabsf(p.yaw - p.body_yaw));

  return (still_ok && walk_ok && first_ok) ? 0 : 1;
}

/* Eyes are boxes, and a box that sits inside another box is not a subtle problem:
 * the depth test throws it away and the animal is blind in the render. Three of
 * the four rigs had exactly that - a black dot authored a few centimetres behind
 * the head's own face - so every rig gets asked, in its own coordinates, whether
 * either bead is swallowed whole by some other box. */
static int eyes_check(void) {
  int bad = 0;
  for (int s = 0; s < SPECIES_COUNT; ++s) {
    BoxInst b[RIG_MAX_BOXES];
    vec3 at = v3(0.0f, 0.0f, 0.0f); /* authored rig space */
    int n = rig_animal(b, RIG_MAX_BOXES, (Species)s, at, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    int beads = 0;
    for (int i = 0; i < n; ++i) {
      if (b[i].tile != TL_EYE) continue;
      ++beads;
      for (int j = 0; j < n; ++j) {
        if (j == i || b[j].tile == TL_EYE) continue;
        bool inside = fabsf(b[i].x - b[j].x) + b[i].hx <= b[j].hx + 1e-4f &&
                      fabsf(b[i].y - b[j].y) + b[i].hy <= b[j].hy + 1e-4f &&
                      fabsf(b[i].z - b[j].z) + b[i].hz <= b[j].hz + 1e-4f;
        if (inside) {
          printf("FAIL %s: eye %d is inside box %d (tile %d), so nothing draws\n",
                 species_name((Species)s), i, j, b[j].tile);
          bad = 1;
        }
      }
    }
    if (beads != 2) {
      printf("FAIL %s: %d eye beads, expected 2\n", species_name((Species)s), beads);
      bad = 1;
    } else {
      printf("PASS %s: two beads proud of the face\n", species_name((Species)s));
    }
  }
  return bad;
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

  int bad = head_pitch_check();
  bad += eyes_check();
  bad += body_yaw_check(w);
  printf(bad ? "\nPOSE CHECK FAILED\n" : "\nall pose checks passed\n");
  return bad ? 1 : 0;
}
