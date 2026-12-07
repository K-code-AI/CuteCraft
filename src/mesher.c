#include "mesher.h"
#include "atlas.h"

#include <stdlib.h>
#include <string.h>

#define WATER_TOP 0.87f

static const int face_axis[FACE_COUNT] = {0, 0, 1, 1, 2, 2};
static const int face_sign[FACE_COUNT] = {1, -1, 1, -1, 1, -1};
static const int face_delta[FACE_COUNT][3] = {{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                              {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};

/* Corner positions in unit-cube space and matching tile coordinates.
 * t = 0 is the top of the tile image, which lands on the top of the block. */
static const uint8_t corner_pos[FACE_COUNT][4][3] = {
    {{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}, /* +X */
    {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}, /* -X */
    {{0, 1, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 0}}, /* +Y */
    {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, /* -Y */
    {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, /* +Z */
    {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}, /* -Z */
};
static const uint8_t corner_uv[FACE_COUNT][4][2] = {
    {{0, 1}, {0, 0}, {1, 0}, {1, 1}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}},
    {{0, 0}, {0, 1}, {1, 1}, {1, 0}}, {{0, 0}, {1, 0}, {1, 1}, {0, 1}},
    {{0, 1}, {1, 1}, {1, 0}, {0, 0}}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}},
};

/* Directional light per face: sun above, dim under, sides in between. */
static const float face_shade[FACE_COUNT] = {0.78f, 0.78f, 1.0f, 0.5f, 0.88f, 0.88f};
static const float ao_shade[4] = {0.55f, 0.72f, 0.86f, 1.0f};

static void list_reserve(MeshList *l, int verts, int idx) {
  if (l->vcount + verts > l->vcap) {
    int cap = l->vcap ? l->vcap : 1024;
    while (cap < l->vcount + verts) cap *= 2;
    MeshVertex *nv = (MeshVertex *)realloc(l->v, (size_t)cap * sizeof(MeshVertex));
    if (nv) {
      l->v = nv;
      l->vcap = cap;
    }
  }
  if (l->icount + idx > l->icap) {
    int cap = l->icap ? l->icap : 1024;
    while (cap < l->icount + idx) cap *= 2;
    uint32_t *ni = (uint32_t *)realloc(l->i, (size_t)cap * sizeof(uint32_t));
    if (ni) {
      l->i = ni;
      l->icap = cap;
    }
  }
}

void mesh_scratch_init(MeshScratch *s) {
  memset(s, 0, sizeof(*s));
  list_reserve(&s->solid, 4096, 4096);
  list_reserve(&s->water, 512, 512);
}

void mesh_scratch_free(MeshScratch *s) {
  free(s->solid.v);
  free(s->solid.i);
  free(s->water.v);
  free(s->water.i);
  memset(s, 0, sizeof(*s));
}

void mesh_scratch_reset(MeshScratch *s) {
  s->solid.vcount = s->solid.icount = 0;
  s->water.vcount = s->water.icount = 0;
  s->min_y = 32767;
  s->max_y = 0;
}

/* Ambient occlusion for one corner of one face, sampled from the layer the
 * face looks at. Returns 0 (closed in) .. 3 (fully open). */
static int corner_ao(const World *w, int wx, int wy, int wz, int f, int corner) {
  const uint8_t *p = corner_pos[f][corner];
  int axis = face_axis[f];
  int t1 = (axis + 1) % 3, t2 = (axis + 2) % 3;
  int o[3] = {wx, wy, wz};
  o[axis] += face_sign[f];
  int d1 = p[t1] * 2 - 1, d2 = p[t2] * 2 - 1;

  int a1[3] = {o[0], o[1], o[2]};
  a1[t1] += d1;
  int a2[3] = {o[0], o[1], o[2]};
  a2[t2] += d2;
  int a3[3] = {o[0], o[1], o[2]};
  a3[t1] += d1;
  a3[t2] += d2;

  int s1 = world_opaque_at(w, a1[0], a1[1], a1[2]) ? 1 : 0;
  int s2 = world_opaque_at(w, a2[0], a2[1], a2[2]) ? 1 : 0;
  int sc = world_opaque_at(w, a3[0], a3[1], a3[2]) ? 1 : 0;
  if (s1 && s2) return 0;
  return 3 - (s1 + s2 + sc);
}

static bool should_emit(Block self, Block nb) {
  if (k_blocks[nb].opaque) return false;
  if (self == nb && (k_blocks[self].cutout || k_blocks[self].liquid)) return false;
  return true;
}

bool mesh_build_chunk(const World *w, int cx, int cz, MeshScratch *out) {
  const Chunk *c = world_chunk(w, cx, cz);
  if (!c || !c->v) return false;
  mesh_scratch_reset(out);

  int ox = cx * CHUNK_XZ, oz = cz * CHUNK_XZ;
  int height = w->height;

  for (int y = 0; y < height; ++y) {
    for (int lz = 0; lz < CHUNK_XZ; ++lz) {
      for (int lx = 0; lx < CHUNK_XZ; ++lx) {
        Block self = (Block)c->v[(y * CHUNK_XZ + lz) * CHUNK_XZ + lx];
        if (self == BLK_AIR) continue;
        int wx = ox + lx, wz = oz + lz;
        bool liquid = k_blocks[self].liquid;
        MeshList *dst = liquid ? &out->water : &out->solid;

        float top_h = 1.0f;
        if (liquid) {
          if (world_get(w, wx, y + 1, wz) == BLK_WATER) top_h = 1.0f;
          else top_h = WATER_TOP;
        }

        for (int f = 0; f < FACE_COUNT; ++f) {
          if (f == FACE_YM && y == 0) continue; /* bedrock bottom is never seen */
          Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1], wz + face_delta[f][2]);
          if (!should_emit(self, nb)) continue;

          int tile = k_blocks[self].tile[f];
          float u0, v0, u1, v1;
          atlas_tile_uv(tile, &u0, &v0, &u1, &v1);

          int base = dst->vcount;
          list_reserve(dst, 4, 6);
          if (dst->vcount + 4 > dst->vcap || dst->icount + 6 > dst->icap) return false;

          for (int k = 0; k < 4; ++k) {
            const uint8_t *p = corner_pos[f][k];
            MeshVertex *mv = &dst->v[base + k];
            mv->x = (float)lx + (float)p[0];
            mv->y = (float)y + ((p[1] == 1) ? top_h : 0.0f);
            mv->z = (float)lz + (float)p[2];
            float su = corner_uv[f][k][0] ? u1 : u0;
            float st = corner_uv[f][k][1] ? v1 : v0;
            /* shrink the quad a hair so NEAREST sampling never bleeds over */
            mv->u = su;
            mv->v = st;
            int ao = liquid ? 3 : corner_ao(w, wx, y, wz, f, k);
            mv->shade = face_shade[f] * ao_shade[ao];
          }
          dst->vcount = base + 4;
          dst->i[dst->icount++] = (uint32_t)base;
          dst->i[dst->icount++] = (uint32_t)(base + 1);
          dst->i[dst->icount++] = (uint32_t)(base + 2);
          dst->i[dst->icount++] = (uint32_t)base;
          dst->i[dst->icount++] = (uint32_t)(base + 2);
          dst->i[dst->icount++] = (uint32_t)(base + 3);

          if (y < out->min_y) out->min_y = y;
          if (y + 1 > out->max_y) out->max_y = y + 1;
        }
      }
    }
  }
  if (out->max_y > c->top) out->max_y = c->top;
  return out->solid.icount > 0 || out->water.icount > 0;
}
