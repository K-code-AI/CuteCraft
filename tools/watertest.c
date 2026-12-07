/* Throwaway probe: where is the water, and does the mesher turn it into
 * triangles? Built by hand against the host objects, never by the Makefile:
 *   cc tools/watertest.c $(ls build/host/*.o | grep -v main.o) -o build/watertest \
 *      $(pkg-config --cflags --libs sdl2 egl glesv2) -Isrc -lm
 */
#include "cfg.h"
#include "mesher.h"
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

int main(int argc, char **argv) {
  WorldPreset preset = WP_MEDIUM;
  uint32_t seed = (argc > 1) ? (uint32_t)strtoul(argv[1], NULL, 10) : 20231218u;
  cfg_defaults(&cfg);

  World *w = calloc(1, sizeof(*w));
  if (!world_init(w, preset, seed)) {
    printf("world_init failed\n");
    return 1;
  }
  printf("water line %d, size %dx%dx%d, chunks %dx%d\n", w->water_y, w->spec->sx, w->height,
         w->spec->sz, w->gx, w->gz);
  for (int tz = 0; tz < w->gz; ++tz)
    for (int tx = 0; tx < w->gx; ++tx) world_generate_chunk(w, tx, tz);

  /* Column census: how many columns have water exposed at their surface? */
  int exposed = 0, buried = 0, total_water = 0;
  int sample[3] = {-1, -1, -1};
  for (int x = 0; x < w->spec->sx; ++x) {
    for (int z = 0; z < w->spec->sz; ++z) {
      bool col_water = false, col_air_above = false;
      for (int y = 0; y < w->height; ++y) {
        Block b = world_get(w, x, y, z);
        if (b == BLK_WATER) {
          col_water = true;
          total_water++;
        }
        if (b == BLK_WATER && world_get(w, x, y + 1, z) == BLK_AIR) col_air_above = true;
      }
      if (col_water) {
        if (col_air_above) {
          exposed++;
          if (sample[0] < 0) {
            /* topmost water of this column */
            for (int y = w->height - 1; y >= 0; --y)
              if (world_get(w, x, y, z) == BLK_WATER) {
                sample[0] = x;
                sample[1] = y;
                sample[2] = z;
                break;
              }
          }
        } else
          buried++;
      }
    }
  }
  printf("columns with water: %d exposed to air, %d fully buried; %d water voxels\n", exposed,
         buried, total_water);
  if (sample[0] >= 0)
    printf("sample pond surface at %d %d %d (block above: %d)\n", sample[0], sample[1], sample[2],
           (int)world_get(w, sample[0], sample[1] + 1, sample[2]));
  else
    printf("NO EXPOSED WATER ANYWHERE\n");

  /* How far is the nearest shore from where a player actually starts? */
  {
    float sp[3];
    world_find_spawn(w, sp);
    float best = 1e9f;
    int bx = 0, bz = 0;
    for (int x = 0; x < w->spec->sx; ++x)
      for (int z = 0; z < w->spec->sz; ++z) {
        int sy = world_surface_y(w, x, z);
        if (sy > w->water_y) continue; /* a shore column: the land next to water */
        float dx = (float)x - sp[0], dz = (float)z - sp[2];
        float d = sqrtf(dx * dx + dz * dz);
        if (d < best) { best = d; bx = x; bz = z; }
      }
    printf("spawn %.1f %.1f %.1f, nearest shore %d blocks away at %d,%d\n", sp[0], sp[1], sp[2],
           best > 1e8f ? -1 : (int)best, bx, bz);
  }

  /* Does the mesher emit water geometry for that chunk? */
  MeshScratch ms;
  mesh_scratch_init(&ms);
  int cx = (sample[0] >= 0) ? sample[0] / CHUNK_XZ : 0;
  int cz = (sample[2] >= 0) ? sample[2] / CHUNK_XZ : 0;
  int wtri_all = 0, stri_all = 0, chunks_with_water = 0;
  for (int tz = 0; tz < w->gz; ++tz) {
    for (int tx = 0; tx < w->gx; ++tx) {
      mesh_scratch_reset(&ms);
      mesh_build_chunk(w, tx, tz, &ms);
      stri_all += ms.solid.icount / 3;
      wtri_all += ms.water.icount / 3;
      if (ms.water.icount > 0) chunks_with_water++;
    }
  }
  printf("mesh: %d solid tris, %d water tris across %d chunks (%d chunks have water)\n", stri_all,
         wtri_all, w->gx * w->gz, chunks_with_water);
  mesh_scratch_reset(&ms);
  mesh_build_chunk(w, cx, cz, &ms);
  printf("chunk %d,%d: %d solid tris, %d water tris\n", cx, cz, ms.solid.icount / 3,
         ms.water.icount / 3);
  for (int i = 0; i < ms.water.vcount && i < 8; ++i)
    printf("  wv[%d] %.2f %.2f %.2f uv %.3f %.3f shade %.2f\n", i, ms.water.v[i].x,
           ms.water.v[i].y, ms.water.v[i].z, ms.water.v[i].u, ms.water.v[i].v,
           ms.water.v[i].shade);
  mesh_scratch_free(&ms);
  return 0;
}
