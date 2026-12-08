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

/* Most boxes a single shape can need: a fence post plus two rails on each
 * of its four connected sides. */
#define SHAPE_BOUNDS_MAX 10

/* The drawn geometry of one block as axis-aligned boxes inside its cell,
 * each {x0,x1,y0,y1,z0,z1} in cell-local space. Used for the selection
 * outline and for ray targeting, so both fit the shape instead of the
 * whole cell. Returns the number of boxes written (1..SHAPE_BOUNDS_MAX). */
int world_shape_bounds(const World *w, int x, int y, int z, Block self,
                       float out[SHAPE_BOUNDS_MAX][6]);

#endif /* FOX_MESHER_H */
