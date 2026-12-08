/* CuteCraft - chunk mesher.
 *
 * Turns one chunk column into three triangle lists (opaque, glass, water).
 * Ambient occlusion and a per-face directional shade are baked into the
 * vertex, so the fragment shader only has to fetch a texel and apply fog.
 * Self-lit blocks bake a full-brightness shade instead.
 */
#ifndef FOX_MESHER_H
#define FOX_MESHER_H

#include "world.h"
#include <stdint.h>

typedef struct {
  float x, y, z; /* chunk local, so the shader can add uOrigin */
  float u, v;
  float shade;   /* baked AO x face light */
} MeshVertex;

typedef struct {
  MeshVertex *v;
  int vcount, vcap;
  uint32_t *i;
  int icount, icap;
} MeshList;

typedef struct {
  MeshList solid; /* includes alpha-tested leaves */
  MeshList glass; /* blended, writes depth: clear and stained glass, panes */
  MeshList water;
  int min_y, max_y;
} MeshScratch;

void mesh_scratch_init(MeshScratch *s);
void mesh_scratch_free(MeshScratch *s);
void mesh_scratch_reset(MeshScratch *s);

/* Builds one chunk. Returns false when nothing to draw. */
bool mesh_build_chunk(const World *w, int cx, int cz, MeshScratch *out);

#endif /* FOX_MESHER_H */
