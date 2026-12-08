/* Probe: does the ray that picks the highlighted block really travel along the
 * crosshair? Built by hand against the host objects, never by the Makefile:
 *   cc -O1 -g -Isrc tools/aimcheck.c $(ls build/host/*.o | grep -v main.o) \
 *      -o build/aimcheck $(pkg-config --cflags --libs sdl2 egl glesv2) -lm
 *
 * The complaint was that looking straight down marked the block in front of you.
 * The DDA's first boundary test is compared here against a dumb march that steps
 * a hundredth of a block at a time: whichever voxel that march enters first is
 * the one the crosshair sits on, and the two must agree.
 */
#include "cfg.h"
#include "mat.h"
#include "world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

/* The honest, slow answer: walk the ray and take the first voxel that is not air. */
static int brute_hit(const World *w, vec3 o, vec3 d, float max_dist, int out[3], float *out_t) {
  const float step = 0.01f;
  for (float t = 0.0f; t <= max_dist; t += step) {
    int ix = (int)floorf(o.x + d.x * t);
    int iy = (int)floorf(o.y + d.y * t);
    int iz = (int)floorf(o.z + d.z * t);
    if (world_get(w, ix, iy, iz) != BLK_AIR) {
      out[0] = ix;
      out[1] = iy;
      out[2] = iz;
      *out_t = t;
      return 1;
    }
  }
  return 0;
}

static void check_ray(const World *w, const char *what, vec3 o, vec3 d, float reach) {
  vec3 hit, n;
  int bx, by, bz, nx, ny, nz;
  Block b = world_raycast_target(w, o, d, reach, &hit, &n, &bx, &by, &bz, &nx, &ny, &nz, false);

  int eb[3] = {0, 0, 0};
  float et = 0.0f;
  int got = brute_hit(w, o, v3norm(d), reach, eb, &et);

  if (!got && b == BLK_AIR) return;
  if (!got || b == BLK_AIR) {
    printf("FAIL %s: dda %s (%d %d %d) vs march %s (%d %d %d)\n", what,
           b == BLK_AIR ? "missed" : "hit", bx, by, bz, got ? "hit" : "missed", eb[0], eb[1], eb[2]);
    ++failures;
    return;
  }

  /* Two things have to hold. The voxel the ray names must be the voxel its own
     entry point falls in - that is the block the crosshair sits on and the block
     a button will break - and the entry must be where the march says the solid
     starts. The march may still pick the block behind a corner it only grazed,
     since it samples a hundredth of a block apart, so a differing index is fine
     as long as both entry points are the same place. */
  float dx = hit.x - (o.x + d.x * et), dy = hit.y - (o.y + d.y * et),
        dz = hit.z - (o.z + d.z * et);
  float off = sqrtf(dx * dx + dy * dy + dz * dz);
  const float tol = 1e-3f; /* the entry lies on a face of the box, not inside it */
  int same_side = (hit.x > (float)bx - tol && hit.x < (float)bx + 1.0f + tol &&
                   hit.y > (float)by - tol && hit.y < (float)by + 1.0f + tol &&
                   hit.z > (float)bz - tol && hit.z < (float)bz + 1.0f + tol);
  if (!same_side || off > 0.05f) {
    printf("FAIL %s: dda (%d %d %d) entry %.3f %.3f %.3f, march entry %.3f (%d %d %d), off %.3f, "
           "eye %.4f %.4f %.4f dir %.4f %.4f %.4f\n",
           what, bx, by, bz, hit.x, hit.y, hit.z, et, eb[0], eb[1], eb[2], off, o.x, o.y, o.z, d.x,
           d.y, d.z);
    ++failures;
  }
}

int main(int argc, char **argv) {
  uint32_t seed = (argc > 1) ? (uint32_t)strtoul(argv[1], NULL, 10) : 1u;
  cfg_defaults(&cfg);

  World *w = calloc(1, sizeof(*w));
  if (!world_init(w, WP_MEDIUM, seed)) {
    printf("world_init failed\n");
    return 1;
  }
  for (int tz = 0; tz < w->gz; ++tz)
    for (int tx = 0; tx < w->gx; ++tx) world_generate_chunk(w, tx, tz);

  float sp[3];
  world_find_spawn(w, sp);
  vec3 foot = v3(sp[0], sp[1], sp[2]);
  int fx = (int)floorf(foot.x), fz = (int)floorf(foot.z);

  /* Straight down from a hover: the marked voxel must be the one under your feet. */
  for (int h = 1; h <= 5; ++h) {
    vec3 eye = v3(foot.x, foot.y + h, foot.z);
    vec3 hit, n;
    int bx, by, bz, nx, ny, nz;
    Block b = world_raycast_target(w, eye, v3(0, -1, 0), 6.0f, &hit, &n, &bx, &by, &bz, &nx, &ny,
                                   &nz, false);
    if (b == BLK_AIR) {
      printf("FAIL straight down from %d: nothing found\n", h);
      ++failures;
    } else if (bx != fx || bz != fz) {
      printf("FAIL straight down from %d: marked %d %d %d, the block under you is %d ? %d\n", h, bx,
             by, bz, fx, fz);
      ++failures;
    } else {
      printf("ok straight down from %d: %d %d %d\n", h, bx, by, bz);
    }
    check_ray(w, "straight down", eye, v3(0, -1, 0), 6.0f);
  }

  /* The pitch the game actually clamps to, in every heading. A near-vertical ray
     is where the first boundary test is easiest to get wrong. */
  for (int i = 0; i < 24; ++i) {
    float yaw = (float)i * 3.14159265f / 12.0f;
    const float pitches[5] = {-1.5f, -1.4f, -1.1f, -0.6f, 0.0f};
    for (int k = 0; k < 5; ++k) {
      vec3 eye = v3(foot.x + 0.5f, foot.y + 2.0f + k, foot.z + 0.5f);
      char tag[64];
      snprintf(tag, sizeof tag, "yaw %.2f pitch %.2f", yaw, pitches[k]);
      check_ray(w, tag, eye, m4_dir(yaw, pitches[k]), 6.0f);
    }
  }

  /* Off-axis origins too: standing exactly in the middle of a voxel hides an
     early step, so scatter the eye across the block. */
  srand(7);
  int rays = 0;
  for (int i = 0; i < 400; ++i) {
    vec3 eye = v3(foot.x + (rand() / (float)RAND_MAX) * 8.0f - 4.0f + 0.5f,
                  foot.y + 1.0f + (rand() / (float)RAND_MAX) * 3.0f,
                  foot.z + (rand() / (float)RAND_MAX) * 8.0f - 4.0f + 0.5f);
    vec3 d = m4_dir((rand() / (float)RAND_MAX) * 6.28f, (rand() / (float)RAND_MAX) * 3.0f - 1.5f);
    check_ray(w, "random", eye, d, 6.0f);
    ++rays;
  }

  printf("%d random rays, %d failures\n", rays, failures);
  world_free(w);
  free(w);
  return failures ? 1 : 0;
}
