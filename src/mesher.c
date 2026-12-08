#include <stdio.h>
#include "mesher.h"
#include "atlas.h"
#include "util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WATER_TOP 0.87f
#define SLAB_H 0.5f     /* a slab fills the bottom half of its cell */
#define PANE_T 0.125f   /* pane plate thickness, centred in the free axis */
#define POST_W 0.25f    /* fence post footprint, centred */
#define RAIL_T 0.125f   /* fence rail thickness, centred on the post */
#define RAIL_LO 0.5f    /* lower rail band, bottom edge */
#define RAIL_HI 0.875f  /* upper rail band, bottom edge */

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
  list_reserve(&s->glass, 512, 512);
  list_reserve(&s->water, 512, 512);
}

void mesh_scratch_free(MeshScratch *s) {
  free(s->solid.v);
  free(s->solid.i);
  free(s->glass.v);
  free(s->glass.i);
  free(s->water.v);
  free(s->water.i);
  memset(s, 0, sizeof(*s));
}

void mesh_scratch_reset(MeshScratch *s) {
  s->solid.vcount = s->solid.icount = 0;
  s->glass.vcount = s->glass.icount = 0;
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

/* A neighbour only hides one of our faces when it fills its whole cell: a
 * slab or a stair is opaque but leaves half the cell open, so culling a face
 * that reaches above their half against them left a see-through hole. Full
 * cells cull everything; partial ones only the lower half they occupy. */
static bool nb_full_cell(Block nb) {
  return k_blocks[nb].opaque && k_blocks[nb].shape == SHAPE_FULL;
}

static bool should_emit(Block self, Block nb) {
  /* A full-cell neighbour hides the whole face; a slab or stair only hides
   * the part it would actually cover, and that part is never all of it. */
  if (nb_full_cell(nb)) return false;
  const BlockInfo *bi = &k_blocks[self];
  if (self == nb && (bi->cutout || bi->liquid || bi->blend)) return false;
  return true;
}

/* ------------------------------------------------------------------ quads */

/* One quad in cell-local space with per-corner tile coordinates. */
typedef struct {
  float x[4], y[4], z[4];
  uint8_t su[4], sv[4];
} Quad;

/* One quad in cell-local space with per-corner tile coordinates. The
 * sub-rectangle (su0..sv1, fractions of the tile image) says where inside
 * the tile the 0/1 corner selectors land; the plain wrappers below use the
 * whole tile. */
static bool push_quad_rect(MeshList *dst, int lx, int y, int lz, const Quad *q, int tile,
                           float shade, float su0, float su1, float sv0, float sv1,
                           bool two_sided) {
  int base = dst->vcount;
  int nidx = two_sided ? 12 : 6;
  list_reserve(dst, 4, nidx);
  if (dst->vcount + 4 > dst->vcap || dst->icount + nidx > dst->icap) return false;
  float u0, v0, u1, v1;
  atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
  float ru0 = u0 + (u1 - u0) * su0, ru1 = u0 + (u1 - u0) * su1;
  float rv0 = v0 + (v1 - v0) * sv0, rv1 = v0 + (v1 - v0) * sv1;
  for (int k = 0; k < 4; ++k) {
    MeshVertex *mv = &dst->v[base + k];
    mv->x = (float)lx + q->x[k];
    mv->y = (float)y + q->y[k];
    mv->z = (float)lz + q->z[k];
    mv->u = q->su[k] ? ru1 : ru0;
    mv->v = q->sv[k] ? rv1 : rv0;
    mv->shade = shade;
  }
  dst->vcount = base + 4;
  uint32_t b = (uint32_t)base;
  dst->i[dst->icount++] = b;
  dst->i[dst->icount++] = b + 1;
  dst->i[dst->icount++] = b + 2;
  dst->i[dst->icount++] = b;
  dst->i[dst->icount++] = b + 2;
  dst->i[dst->icount++] = b + 3;
  if (two_sided) {
    dst->i[dst->icount++] = b;
    dst->i[dst->icount++] = b + 2;
    dst->i[dst->icount++] = b + 1;
    dst->i[dst->icount++] = b;
    dst->i[dst->icount++] = b + 3;
    dst->i[dst->icount++] = b + 2;
  }
  return true;
}

static bool push_quad(MeshList *dst, int lx, int y, int lz, const Quad *q, int tile,
                      float shade) {
  return push_quad_rect(dst, lx, y, lz, q, tile, shade, 0.0f, 1.0f, 0.0f, 1.0f, false);
}

/* Both windings of one quad: crossed plants must show from either side. */
static bool push_quad_ds(MeshList *dst, int lx, int y, int lz, const Quad *q, int tile,
                         float shade) {
  return push_quad_rect(dst, lx, y, lz, q, tile, shade, 0.0f, 1.0f, 0.0f, 1.0f, true);
}

/* A quad on one face of an axis-aligned box given as {x0,x1,y0,y1,z0,z1} in
 * cell-local coordinates, with the same corner order the face table uses. */
static void box_face_quad(Quad *q, int f, const float b[6]) {
  for (int k = 0; k < 4; ++k) {
    const uint8_t *p = corner_pos[f][k];
    q->x[k] = p[0] ? b[1] : b[0];
    q->y[k] = p[1] ? b[3] : b[2];
    q->z[k] = p[2] ? b[5] : b[4];
    q->su[k] = corner_uv[f][k][0];
    q->sv[k] = corner_uv[f][k][1];
  }
}

static void set_quad(Quad *q, const float *x, const float *y, const float *z, const uint8_t *su,
                     const uint8_t *sv) {
  for (int k = 0; k < 4; ++k) {
    q->x[k] = x[k];
    q->y[k] = y[k];
    q->z[k] = z[k];
    q->su[k] = su[k];
    q->sv[k] = sv[k];
  }
}

/* Self-lit decoration bakes full brightness; everything else keeps the
 * directional shade it is given. */
static float lit(const BlockInfo *bi, float shade) { return bi->emit ? 1.0f : shade; }

/* --------------------------------------------------------------- shapes */

static bool mesh_slab(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  const BlockInfo *bi = &k_blocks[self];
  static const int sides[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  bool ok = true;
  for (int s = 0; s < 4; ++s) {
    int f = sides[s];
    Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1], wz + face_delta[f][2]);
    if (k_blocks[nb].opaque) continue;
    float b[6] = {0, 1, 0, SLAB_H, 0, 1};
    Quad q;
    box_face_quad(&q, f, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[f], lit(bi, face_shade[f]));
  }
  Block ab = world_get(w, wx, y + 1, wz);
  if (!nb_full_cell(ab) && ab != self) {
    float b[6] = {0, 1, SLAB_H, SLAB_H, 0, 1};
    Quad q;
    box_face_quad(&q, FACE_YP, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YP], lit(bi, face_shade[FACE_YP]));
  }
  if (y > 0) {
    Block bb = world_get(w, wx, y - 1, wz);
    if (!nb_full_cell(bb)) {
      float b[6] = {0, 1, 0, 0, 0, 1};
      Quad q;
      box_face_quad(&q, FACE_YM, b);
      ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YM], lit(bi, face_shade[FACE_YM]));
    }
  }
  return ok;
}

/* Plant tufts: every blade is one thin double-sided quad standing at its
 * own spot, yaw and height inside the cell and sampling its own vertical
 * strip of the plant tile, so a plant reads as a clump with depth instead
 * of a flat X. The layout varies with the cell coordinates, so a field is
 * not a row of identical stamps and nothing extra is stored. */
typedef struct {
  int strips; /* vertical strips of the tile, one plant motif each */
  int blades; /* quads emitted per cell */
  float h;    /* blade height as a fraction of the cell */
  float w;    /* blade width in cells */
} TuftSpec;

static TuftSpec tuft_spec(int tile) {
  switch (tile) {
  case TL_V_GRASS: return (TuftSpec){5, 7, 0.62f, 0.18f};
  case TL_V_TALL_GRASS: return (TuftSpec){6, 9, 0.88f, 0.17f};
  case TL_V_FERN: return (TuftSpec){1, 5, 0.62f, 0.48f};
  case TL_V_BUSH: return (TuftSpec){1, 5, 0.60f, 0.50f};
  case TL_V_FLOWER_RED:
  case TL_V_FLOWER_YELLOW: return (TuftSpec){1, 2, 0.70f, 0.40f};
  case TL_V_TALL_FLOWER: return (TuftSpec){1, 2, 0.94f, 0.34f};
  case TL_V_MUSHROOM_RED:
  case TL_V_MUSHROOM_BROWN: return (TuftSpec){1, 4, 0.42f, 0.34f};
  case TL_V_SAPLING: return (TuftSpec){1, 2, 0.82f, 0.46f};
  default: return (TuftSpec){1, 2, 0.70f, 0.30f};
  }
}

static bool mesh_tuft(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  const BlockInfo *bi = &k_blocks[self];
  (void)w;
  int t = bi->tile[FACE_YP];
  float shade = lit(bi, 0.92f);
  TuftSpec sp = tuft_spec(t);
  int off = (int)(fox_hashf(wx, 7, wz, 17u) * 1000.0f);
  bool ok = true;
  for (int i = 0; i < sp.blades; ++i) {
    float h1 = fox_hashf(wx, i, wz, 101u);
    float h2 = fox_hashf(wz, i + 1, wx, 202u);
    float h3 = fox_hashf(wx + 3 * i, y + 5, wz + 7 * i, 303u);
    float yaw = h1 * 6.2831853f + i * 2.3999632f; /* jittered golden-angle spread */
    float rad = 0.05f + 0.17f * h2;
    float cx = 0.5f + rad * cosf(yaw), cz = 0.5f + rad * sinf(yaw);
    float bh = sp.h * (0.72f + 0.5f * h3);
    float hw = sp.w * 0.5f;
    float dx = cosf(yaw) * hw, dz = sinf(yaw) * hw;
    float lean_x = 0.12f * (h2 - 0.5f), lean_z = 0.12f * (h1 - 0.5f);
    float x[4] = {cx - dx, cx + dx, cx + dx + lean_x, cx - dx + lean_x};
    float z[4] = {cz - dz, cz + dz, cz + dz + lean_z, cz - dz + lean_z};
    float ys[4] = {0, 0, bh, bh};
    uint8_t su[4] = {0, 1, 1, 0}, sv[4] = {1, 1, 0, 0};
    Quad q;
    set_quad(&q, x, ys, z, su, sv);
    int strip = (off + i) % sp.strips;
    float s0 = (float)strip / sp.strips, s1 = (float)(strip + 1) / sp.strips;
    ok &= push_quad_rect(dst, lx, y, lz, &q, t, shade, s0, s1, 0.0f, 1.0f, true);
  }
  return ok;
}

/* Torches and candles are small objects, not cards: a slim prism for the
 * stick or wax body with a capped top, and a pair of crossed flame cards
 * above it, so both read as objects from every side. UV rects pull the body
 * and flame regions out of the tile instead of stretching the whole image. */
typedef struct {
  float hw;                  /* half width of the body prism */
  float body_h;              /* top of the body prism */
  float bs0, bs1, bv0, bv1;  /* body UV rect inside the tile */
  float f0, f1, fw;          /* flame card base, tip and half width */
  float fs0, fs1, fv0, fv1;  /* flame UV rect inside the tile */
} TorchSpec;

static TorchSpec torch_spec(int tile) {
  TorchSpec sp;
  if (tile == TL_CANDLE) {
    sp = (TorchSpec){0.13f, 0.45f, 0.375f, 0.625f, 0.3125f, 1.0f,
                     0.42f, 0.80f, 0.14f, 0.4375f, 0.5625f, 0.094f, 0.25f};
  } else {
    sp = (TorchSpec){0.09f, 0.62f, 0.4375f, 0.5625f, 0.375f, 1.0f,
                     0.58f, 0.98f, 0.17f, 0.406f, 0.594f, 0.1875f, 0.375f};
  }
  return sp;
}

static bool mesh_torch(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                       Block self) {
  const BlockInfo *bi = &k_blocks[self];
  (void)w;
  int t = bi->tile[FACE_YP];
  TorchSpec sp = torch_spec(t);
  float shade = lit(bi, 0.95f);
  bool ok = true;

  /* body prism: one outward quad per side, plus a cap on top */
  static const float side[4][4] = {{-1, -1, 1, -1}, {1, -1, 1, 1}, {1, 1, -1, 1}, {-1, 1, -1, -1}};
  for (int f = 0; f < 4; ++f) {
    Quad q;
    float ax = 0.5f + side[f][0] * sp.hw, az = 0.5f + side[f][1] * sp.hw;
    float bx = 0.5f + side[f][2] * sp.hw, bz = 0.5f + side[f][3] * sp.hw;
    float xs[4] = {ax, bx, bx, ax};
    float ys[4] = {0, 0, sp.body_h, sp.body_h};
    float zs[4] = {az, bz, bz, az};
    uint8_t su[4] = {0, 1, 1, 0}, sv[4] = {1, 1, 0, 0};
    set_quad(&q, xs, ys, zs, su, sv);
    ok &= push_quad_rect(dst, lx, y, lz, &q, t, shade, sp.bs0, sp.bs1, sp.bv0, sp.bv1, true);
  }
  {
    Quad q;
    float h = sp.hw;
    float xs[4] = {0.5f - h, 0.5f + h, 0.5f + h, 0.5f - h};
    float ys[4] = {sp.body_h, sp.body_h, sp.body_h, sp.body_h};
    float zs[4] = {0.5f - h, 0.5f - h, 0.5f + h, 0.5f + h};
    uint8_t su[4] = {0, 1, 1, 0}, sv[4] = {0, 0, 1, 1};
    set_quad(&q, xs, ys, zs, su, sv);
    float sm = (sp.bs0 + sp.bs1) * 0.5f;
    ok &= push_quad_rect(dst, lx, y, lz, &q, t, shade, sm, sm, sp.bv0, sp.bv0 + 0.05f, false);
  }

  /* flame: two crossed cards, each sampling the flame region of the tile */
  for (int f = 0; f < 2; ++f) {
    Quad q;
    float d = sp.fw * (f ? 1.0f : 0.0f);
    float xs[4] = {0.5f - d, 0.5f + d, 0.5f + d, 0.5f - d};
    float ys[4] = {sp.f0, sp.f0, sp.f1, sp.f1};
    float zs[4] = {f ? 0.5f - sp.fw : 0.5f, f ? 0.5f + sp.fw : 0.5f,
                   f ? 0.5f + sp.fw : 0.5f, f ? 0.5f - sp.fw : 0.5f};
    uint8_t su[4] = {0, 1, 1, 0}, sv[4] = {1, 1, 0, 0};
    set_quad(&q, xs, ys, zs, su, sv);
    ok &= push_quad_rect(dst, lx, y, lz, &q, t, shade, sp.fs0, sp.fs1, sp.fv0, sp.fv1, true);
  }
  return ok;
}

/* Vines hang from whichever solid side faces touch them: one quad per
 * connected wall, double-sided so walking through still shows the strands. */
static bool mesh_vine(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  const BlockInfo *bi = &k_blocks[self];
  int tile = bi->tile[FACE_YP];
  static const int sides[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  for (int si = 0; si < 4; ++si) {
    int f = sides[si];
    Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1],
                         wz + face_delta[f][2]);
    if (nb == self || !k_blocks[nb].solid) continue;
    Quad q;
    float xs[4], ys[4], zs[4];
    uint8_t su[4], sv[4];
    for (int k = 0; k < 4; ++k) {
      xs[k] = (float)corner_pos[f][k][0];
      ys[k] = (float)corner_pos[f][k][1];
      zs[k] = (float)corner_pos[f][k][2];
      su[k] = corner_uv[f][k][0];
      sv[k] = corner_uv[f][k][1];
      /* nudge off the host wall so the strands never z-fight with it */
      xs[k] -= (float)face_delta[f][0] * 0.04f;
      ys[k] -= (float)face_delta[f][1] * 0.04f;
      zs[k] -= (float)face_delta[f][2] * 0.04f;
    }
    set_quad(&q, xs, ys, zs, su, sv);
    if (!push_quad_ds(dst, lx, y, lz, &q, tile, 0.9f)) return false;
  }
  return true;
}


/* A closed decorative box: six double-sided quads. Wall and pillar shafts
 * and caps are built from these. */
static bool mesh_box(MeshList *dst, int lx, int y, int lz, const float b[6], int tile,
                     float shade) {
  bool ok = true;
  for (int f = 0; f < FACE_COUNT; ++f) {
    Quad q;
    box_face_quad(&q, f, b);
    ok &= push_quad_ds(dst, lx, y, lz, &q, tile, shade);
  }
  return ok;
}

static bool mesh_wall(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  const BlockInfo *bi = &k_blocks[self];
  (void)w; (void)wx; (void)wz; (void)lx; (void)lz;
  int tile = bi->tile[FACE_YP];
  float shaft[6] = {0.22f, 0.78f, 0, 0.82f, 0.22f, 0.78f};
  float cap[6] = {0.12f, 0.88f, 0.82f, 1.0f, 0.12f, 0.88f};
  return mesh_box(dst, lx, y, lz, shaft, tile, 0.9f) &&
         mesh_box(dst, lx, y, lz, cap, tile, 0.95f);
}

static bool mesh_pillar(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                        Block self) {
  const BlockInfo *bi = &k_blocks[self];
  (void)w; (void)wx; (void)wz; (void)lx; (void)lz;
  int tile = bi->tile[FACE_YP];
  float shaft[6] = {0.25f, 0.75f, 0, 0.88f, 0.25f, 0.75f};
  float cap[6] = {0.15f, 0.85f, 0.88f, 1.0f, 0.15f, 0.85f};
  return mesh_box(dst, lx, y, lz, shaft, tile, 0.9f) &&
         mesh_box(dst, lx, y, lz, cap, tile, 0.95f);
}


/* Gates and doors take their orientation from a solid frame the way panes
 * do; with no frame at all they fall back to running along X. */
static bool orient_along_x(const World *w, int wx, int y, int wz) {
  if (k_blocks[world_get(w, wx + 1, y, wz)].solid ||
      k_blocks[world_get(w, wx - 1, y, wz)].solid)
    return true;
  if (k_blocks[world_get(w, wx, y, wz + 1)].solid ||
      k_blocks[world_get(w, wx, y, wz - 1)].solid)
    return false;
  return true;
}

/* A closed gate is one alpha-tested panel across the cell; the open id
 * swings that panel a quarter turn on its hinge. */

/* Lamps: a street lamp is pole plus glowing head; a lantern sits on a small
 * base; a hanging lantern drops from a chain under its ceiling block. */
static bool mesh_lamp(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  (void)w; (void)wx; (void)wz;
  const BlockInfo *bi = &k_blocks[self];
  int tile = bi->tile[FACE_YP];
  float lit_s = lit(bi, 0.95f);
  /* The iron parts wear the iron plate tile: stretching the glowing cage art
   * over a pole or a cap made the metal read as a floating sprite. */
  if (self == BLK_HANGING_LANTERN) {
    const float chain[6] = {0.47f, 0.53f, 0.72f, 1.0f, 0.47f, 0.53f};
    const float body[6] = {0.30f, 0.70f, 0.28f, 0.72f, 0.30f, 0.70f};
    return mesh_box(dst, lx, y, lz, chain, TL_IRON, 0.85f) &&
           mesh_box(dst, lx, y, lz, body, tile, lit_s);
  }
  if (self == BLK_STREET_LAMP) {
    const float pole[6] = {0.45f, 0.55f, 0.0f, 0.78f, 0.45f, 0.55f};
    const float head[6] = {0.28f, 0.72f, 0.78f, 1.0f, 0.28f, 0.72f};
    return mesh_box(dst, lx, y, lz, pole, TL_IRON, 0.9f) &&
           mesh_box(dst, lx, y, lz, head, tile, lit_s);
  }
  const float base[6] = {0.30f, 0.70f, 0.0f, 0.08f, 0.30f, 0.70f};
  const float body[6] = {0.32f, 0.68f, 0.08f, 0.62f, 0.32f, 0.68f};
  const float cap[6] = {0.26f, 0.74f, 0.62f, 0.72f, 0.26f, 0.74f};
  return mesh_box(dst, lx, y, lz, base, TL_IRON, 0.9f) &&
         mesh_box(dst, lx, y, lz, body, tile, lit_s) &&
         mesh_box(dst, lx, y, lz, cap, TL_IRON, 0.9f);
}

/* A carpet is a wafer-thin rug; walk-through and cheap to draw. */
static bool mesh_carpet(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                        Block self) {
  (void)w; (void)wx; (void)y; (void)wz;
  const BlockInfo *bi = &k_blocks[self];
  const float b[6] = {0.0f, 1.0f, 0.0f, 0.08f, 0.0f, 1.0f};
  return mesh_box(dst, lx, y, lz, b, bi->tile[FACE_YP], 0.95f);
}

/* A painting clings to the first solid side face; with no wall around it
 * it defaults to facing +Z so it is never silently invisible. */
static bool mesh_paint(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                       Block self) {
  const BlockInfo *bi = &k_blocks[self];
  int tile = bi->tile[FACE_YP];
  static const int sides[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  int f = FACE_ZP;
  for (int si = 0; si < 4; ++si) {
    Block nb = world_get(w, wx + face_delta[sides[si]][0], y, wz + face_delta[sides[si]][2]);
    if (nb != self && k_blocks[nb].solid) { f = sides[si]; break; }
  }
  Quad q;
  for (int k = 0; k < 4; ++k) {
    const uint8_t *p = corner_pos[f][k];
    q.x[k] = face_delta[f][0] > 0 ? 0.98f : (face_delta[f][0] < 0 ? 0.02f : (p[0] ? 0.94f : 0.06f));
    q.y[k] = p[1] ? 0.94f : 0.06f;
    q.z[k] = face_delta[f][2] > 0 ? 0.98f : (face_delta[f][2] < 0 ? 0.02f : (p[2] ? 0.94f : 0.06f));
    q.su[k] = corner_uv[f][k][0];
    q.sv[k] = corner_uv[f][k][1];
  }
  return push_quad_ds(dst, lx, y, lz, &q, tile, 0.95f);
}

static bool mesh_gate(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  const BlockInfo *bi = &k_blocks[self];
  bool open = self == BLK_GATE_OPEN;
  bool ax = orient_along_x(w, wx, y, wz);
  static const uint8_t su[4] = {0, 1, 1, 0}, sv[4] = {1, 1, 0, 0};
  float x[4], yy[4] = {0, 0, 0.85f, 0.85f}, z[4];
  if (!open) {
    if (ax) {
      x[0] = 0.05f; x[1] = 0.95f; x[2] = 0.95f; x[3] = 0.05f;
      z[0] = z[1] = z[2] = z[3] = 0.5f;
    } else {
      z[0] = 0.05f; z[1] = 0.95f; z[2] = 0.95f; z[3] = 0.05f;
      x[0] = x[1] = x[2] = x[3] = 0.5f;
    }
  } else if (ax) {
    z[0] = 0.1f; z[1] = 0.9f; z[2] = 0.9f; z[3] = 0.1f;
    x[0] = x[1] = x[2] = x[3] = 0.12f;
  } else {
    x[0] = 0.1f; x[1] = 0.9f; x[2] = 0.9f; x[3] = 0.1f;
    z[0] = z[1] = z[2] = z[3] = 0.12f;
  }
  Quad q;
  set_quad(&q, x, yy, z, su, sv);
  return push_quad_ds(dst, lx, y, lz, &q, bi->tile[FACE_YP], 0.9f);
}

/* Doors fill two cells. Each half meshes its own box: closed it lies flat in
 * the doorway, open it swings a quarter turn on the hinge edge. */
static bool mesh_door(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  bool open = self == BLK_DOOR_OPEN;
  Block ab = world_get(w, wx, y + 1, wz);
  int tile = k_blocks[ab].shape == SHAPE_DOOR ? TL_DOOR_BOT : TL_DOOR_TOP;
  bool ax = orient_along_x(w, wx, y, wz);
  float b[6];
  if (!open) {
    /* closed panel spans the cell across the wall */
    if (ax) { b[0] = 0.02f; b[1] = 0.98f; b[4] = 0.44f; b[5] = 0.56f; }
    else    { b[0] = 0.44f; b[1] = 0.56f; b[4] = 0.02f; b[5] = 0.98f; }
  } else {
    if (ax) { b[0] = 0.08f; b[1] = 0.22f; b[4] = 0.05f; b[5] = 0.95f; }
    else    { b[0] = 0.05f; b[1] = 0.95f; b[4] = 0.08f; b[5] = 0.22f; }
  }
  b[2] = 0; b[3] = 1;
  return mesh_box(dst, lx, y, lz, b, tile, 0.9f);
}

/* The pot is a small tapered box on the ground: four slanted walls and a lid.
 * Double-sided so it reads from any angle without caring about winding. */
#define POT_R 0.30f /* rim half-width */
#define POT_B 0.20f /* bottom half-width */
#define POT_H 0.40f /* height */
static bool mesh_pot(MeshList *dst, int lx, int y, int lz, Block self) {
  const BlockInfo *bi = &k_blocks[self];
  int tile = bi->tile[FACE_YP];
  for (int side = 0; side < 4; ++side) {
    Quad q;
    float xs[4], ys[4], zs[4];
    uint8_t su[4] = {0, 1, 1, 0}, sv[4] = {0, 0, 1, 1};
    /* rim two, base two, in order around the quad so the walls never twist */
    float along[4] = {POT_R, -POT_R, -POT_B, POT_B};
    for (int k = 0; k < 4; ++k) {
      bool top = k < 2;
      float a = along[k]; /* along the wall */
      float dep = top ? POT_R : POT_B; /* depth out of the wall */
      if (side == 0 || side == 1) { /* walls facing +/-X */
        xs[k] = 0.5f + (side == 0 ? dep : -dep);
        zs[k] = 0.5f + a;
      } else { /* walls facing +/-Z */
        zs[k] = 0.5f + (side == 2 ? dep : -dep);
        xs[k] = 0.5f + a;
      }
      ys[k] = top ? POT_H : 0.0f;
    }
    set_quad(&q, xs, ys, zs, su, sv);
    if (!push_quad_ds(dst, lx, y, lz, &q, tile, 0.88f)) return false;
  }
  /* lid */
  Quad q;
  float xs[4] = {0.5f - POT_R, 0.5f - POT_R, 0.5f + POT_R, 0.5f + POT_R};
  float ys[4] = {POT_H, POT_H, POT_H, POT_H};
  float zs[4] = {0.5f - POT_R, 0.5f + POT_R, 0.5f + POT_R, 0.5f - POT_R};
  uint8_t su[4] = {0, 0, 1, 1}, sv[4] = {0, 1, 1, 0};
  set_quad(&q, xs, ys, zs, su, sv);
  if (!push_quad_ds(dst, lx, y, lz, &q, tile, 0.95f)) return false;
  return true;
}

/* A pane is a thin plate whose plane turns to face the sides it connects to,
 * so a row of panes reads as one wall. Orientation is derived from the
 * neighbours here, never stored. */
static bool mesh_pane(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                      Block self) {
  const BlockInfo *bi = &k_blocks[self];
  bool connX = world_get(w, wx + 1, y, wz) == self || world_get(w, wx - 1, y, wz) == self;
  bool connZ = world_get(w, wx, y, wz + 1) == self || world_get(w, wx, y, wz - 1) == self;
  bool thinZ = connX || !connZ; /* the wall runs along the connected axis */
  float t0 = 0.5f - PANE_T * 0.5f, t1 = 0.5f + PANE_T * 0.5f;
  float x0, x1, z0, z1;
  if (thinZ) {
    x0 = 0, x1 = 1, z0 = t0, z1 = t1;
  } else {
    x0 = t0, x1 = t1, z0 = 0, z1 = 1;
  }
  bool ok = true;
  /* broad faces of the plate */
  for (int s = 0; s < 2; ++s) {
    int f = thinZ ? (s ? FACE_ZM : FACE_ZP) : (s ? FACE_XM : FACE_XP);
    Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1], wz + face_delta[f][2]);
    /* the plate spans the full cell height, so a half-high neighbour leaves
     * its upper part exposed */
    if (nb_full_cell(nb)) continue;
    float b[6] = {x0, x1, 0, 1, z0, z1};
    Quad q;
    box_face_quad(&q, f, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[f], lit(bi, face_shade[f]));
  }
  /* thin edges along the wall: hidden where the wall continues */
  for (int s = 0; s < 2; ++s) {
    int f = thinZ ? (s ? FACE_XM : FACE_XP) : (s ? FACE_ZM : FACE_ZP);
    Block nb = world_get(w, wx + face_delta[f][0], y, wz + face_delta[f][2]);
    if (nb == self || nb_full_cell(nb)) continue;
    float b[6] = {x0, x1, 0, 1, z0, z1};
    /* tuck the cap just inside the plate so it never lands coplanar on a
     * neighbouring slab's side face */
    if (f == FACE_XP) b[1] -= 0.006f;
    else if (f == FACE_XM) b[0] += 0.006f;
    else if (f == FACE_ZP) b[5] -= 0.006f;
    else b[4] += 0.006f;
    Quad q;
    box_face_quad(&q, f, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[f], lit(bi, face_shade[f]));
  }
  /* top and bottom rims */
  for (int s = 0; s < 2; ++s) {
    int f = s ? FACE_YM : FACE_YP;
    if (f == FACE_YM && y == 0) continue;
    Block nb = world_get(w, wx, y + (s ? -1 : 1), wz);
    if (nb == self) continue;
    if (f == FACE_YM) {
      /* the bottom rim sits at the floor of this cell: a slab below ends
       * half a cell short of it, but a stair top or a pane's own rim lies
       * exactly on this plane and already draws there */
      if (nb_full_cell(nb)) continue;
      if (k_blocks[nb].shape == SHAPE_STAIR || k_blocks[nb].shape == SHAPE_PANE) continue;
    } else if (k_blocks[nb].opaque) {
      continue;
    }
    float b[6] = {x0, x1, s ? 0 : 1, s ? 0 : 1, z0, z1};
    Quad q;
    box_face_quad(&q, f, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YP], lit(bi, face_shade[f]));
  }
  return ok;
}

/* A stair rises towards the first solid side neighbour, so stairs hug walls
 * and roofs by themselves. Bottom half plus a raised half on one side. */
static bool mesh_stair(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                       Block self) {
  const BlockInfo *bi = &k_blocks[self];
  int rise = world_stair_rise(w, wx, y, wz, self);
  float bx0 = 0, bx1 = 1, bz0 = 0, bz1 = 1; /* the raised half */
  float ex0 = 0, ex1 = 1, ez0 = 0, ez1 = 1; /* the open half of the top */
  if (rise == FACE_XP) {
    bx0 = 0.5f, ex1 = 0.5f;
  } else if (rise == FACE_XM) {
    bx1 = 0.5f, ex0 = 0.5f;
  } else if (rise == FACE_ZP) {
    bz0 = 0.5f, ez1 = 0.5f;
  } else {
    bz1 = 0.5f, ez0 = 0.5f;
  }
  bool ok = true;
  static const int sides[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  for (int s = 0; s < 4; ++s) {
    int f = sides[s];
    Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1], wz + face_delta[f][2]);
    if (k_blocks[nb].opaque) continue;
    float b[6] = {0, 1, 0, SLAB_H, 0, 1};
    Quad q;
    box_face_quad(&q, f, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[f], lit(bi, face_shade[f]));
  }
  /* the open half of the bottom top, and the raised half's four faces */
  Block ab = world_get(w, wx, y + 1, wz);
  {
    /* This face sits at slab height: whatever is in the cell above starts
     * at the cell boundary, so nothing can ever cover it. Culling it
     * against an opaque neighbour above opened a see-through pocket. */
    float b[6] = {ex0, ex1, SLAB_H, SLAB_H, ez0, ez1};
    Quad q;
    box_face_quad(&q, FACE_YP, b);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YP], lit(bi, 1.0f));
  }
  {
    float b[6] = {bx0, bx1, SLAB_H, 1.0f, bz0, bz1};
    Block nb = world_get(w, wx + face_delta[rise][0], y, wz + face_delta[rise][2]);
    /* A slab neighbour only reaches halfway up this face, so it must not
     * cull the raised half; a stair neighbour draws its own step riser on
     * this plane, so it does. */
    if (!nb_full_cell(nb) && k_blocks[nb].shape != SHAPE_STAIR) {
      Quad q;
      box_face_quad(&q, rise, b);
      ok &= push_quad(dst, lx, y, lz, &q, bi->tile[rise], lit(bi, face_shade[rise]));
    }
    int inner = rise == FACE_XP   ? FACE_XM
                : rise == FACE_XM ? FACE_XP
                : rise == FACE_ZP ? FACE_ZM
                                  : FACE_ZP;
    float ib[6] = {bx0, bx0, SLAB_H, 1.0f, bz0, bz1};
    if (inner == FACE_XM || inner == FACE_XP) {
      ib[0] = ib[1] = 0.5f;
    } else {
      ib[4] = ib[5] = 0.5f;
    }
    Quad q;
    box_face_quad(&q, inner, ib);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[inner], lit(bi, face_shade[inner]));
    /* the two lateral sides of the raised half */
    for (int s = 0; s < 4; ++s) {
      int f = sides[s];
      if (f == rise || (rise <= FACE_XM) == (f <= FACE_XM)) continue; /* skip rise axis */
      Block lnb = world_get(w, wx + face_delta[f][0], y, wz + face_delta[f][2]);
      /* the raised half reaches above a slab neighbour, so only a full cell
       * or a matching stair (whose raised half lies on this same plane)
       * hides it */
      if (nb_full_cell(lnb)) continue;
      if (k_blocks[lnb].shape == SHAPE_STAIR && world_stair_face(lnb) == rise) continue;
      Quad lq;
      box_face_quad(&lq, f, b);
      ok &= push_quad(dst, lx, y, lz, &lq, bi->tile[f], lit(bi, face_shade[f]));
    }
    if (!k_blocks[ab].opaque) {
      Quad tq;
      box_face_quad(&tq, FACE_YP, b);
      ok &= push_quad(dst, lx, y, lz, &tq, bi->tile[FACE_YP], lit(bi, 1.0f));
    }
  }
  if (y > 0) {
    Block bb = world_get(w, wx, y - 1, wz);
    /* Only a full cell reaches the floor plane; a slab below stops half a
     * block short and leaves this face exposed. */
    if (!nb_full_cell(bb)) {
      float b[6] = {0, 1, 0, 0, 0, 1};
      Quad q;
      box_face_quad(&q, FACE_YM, b);
      ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YM], lit(bi, face_shade[FACE_YM]));
    }
  }
  return ok;
}

/* A fence is a centre post plus two rails on every side it connects to, so a
 * run of fences reads as one fence line. */
static bool mesh_fence(const World *w, MeshList *dst, int wx, int y, int wz, int lx, int lz,
                       Block self) {
  const BlockInfo *bi = &k_blocks[self];
  float p0 = 0.5f - POST_W * 0.5f, p1 = 0.5f + POST_W * 0.5f;
  float r0 = 0.5f - RAIL_T * 0.5f, r1 = 0.5f + RAIL_T * 0.5f;
  bool ok = true;
  float pb[6] = {p0, p1, 0, 1, p0, p1};
  static const int sides[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  for (int s = 0; s < 4; ++s) {
    int f = sides[s];
    Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1], wz + face_delta[f][2]);
    /* The post spans the whole cell height, so a slab or stair neighbour
     * only covers its lower half and must not cull the whole face. */
    if (nb_full_cell(nb)) continue;
    Quad q;
    box_face_quad(&q, f, pb);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[f], lit(bi, face_shade[f]));
  }
  Block ab = world_get(w, wx, y + 1, wz);
  if (!k_blocks[ab].opaque) {
    Quad q;
    box_face_quad(&q, FACE_YP, pb);
    ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YP], lit(bi, 1.0f));
  }
  if (y > 0) {
    Block bb = world_get(w, wx, y - 1, wz);
    /* Only a full cell reaches the floor plane the post stands on. */
    if (!nb_full_cell(bb)) {
      Quad q;
      box_face_quad(&q, FACE_YM, pb);
      ok &= push_quad(dst, lx, y, lz, &q, bi->tile[FACE_YM], lit(bi, face_shade[FACE_YM]));
    }
  }
  static const float bands[2] = {RAIL_LO, RAIL_HI};
  for (int s = 0; s < 4; ++s) {
    int f = sides[s];
    Block nb = world_get(w, wx + face_delta[f][0], y, wz + face_delta[f][2]);
    if (!(nb == self || k_blocks[nb].solid)) continue;
    for (int bnd = 0; bnd < 2; ++bnd) {
      float y0 = bands[bnd], y1 = bands[bnd] + RAIL_T;
      float b[6];
      if (f == FACE_XP) {
        b[0] = p1, b[1] = 1, b[4] = r0, b[5] = r1;
      } else if (f == FACE_XM) {
        b[0] = 0, b[1] = p0, b[4] = r0, b[5] = r1;
      } else if (f == FACE_ZP) {
        b[0] = r0, b[1] = r1, b[4] = p1, b[5] = 1;
      } else {
        b[0] = r0, b[1] = r1, b[4] = 0, b[5] = p0;
      }
      b[2] = y0, b[3] = y1;
      /* the two long sides plus top and bottom; the caps meet the post and
       * the neighbour rail, so they are never seen */
      for (int k = 0; k < 4; ++k) {
        int lf = k == 0 ? (f == FACE_XP || f == FACE_XM ? FACE_ZP : FACE_XP)
               : k == 1 ? (f == FACE_XP || f == FACE_XM ? FACE_ZM : FACE_XM)
               : k == 2 ? FACE_YP
                        : FACE_YM;
        Block lnb = world_get(w, wx + face_delta[lf][0], y, wz + face_delta[lf][2]);
        /* The rail bands start at half height, so only a full cell hides
         * their long sides; a slab or stair neighbour leaves them bare. */
        if (nb_full_cell(lnb) && lf != FACE_YP && lf != FACE_YM) continue;
        Quad q;
        box_face_quad(&q, lf, b);
        ok &= push_quad(dst, lx, y, lz, &q, bi->tile[lf], lit(bi, face_shade[lf]));
      }
    }
  }
  return ok;
}

/* --------------------------------------------------------------- bounds */

/* The drawn geometry of a shape as axis-aligned boxes inside the cell, in
 * mesher order {x0,x1,y0,y1,z0,z1}. The selection outline draws one wire
 * frame per box so it fits what is actually there instead of the whole cell,
 * and the targeting ray tests the same boxes so a rug is only hit from above
 * and a lantern only where its body is. Neighbour-derived shapes (pane,
 * stair, fence, vine, gate, door, painting) read the world like the mesher
 * does, so the bounds always match the geometry that was built.
 * Returns the number of boxes written, 1..SHAPE_BOUNDS_MAX. */
int world_shape_bounds(const World *w, int x, int y, int z, Block self,
                       float out[SHAPE_BOUNDS_MAX][6]) {
  const BlockInfo *bi = &k_blocks[self];
  static const int sides[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  int n = 0;
  switch (bi->shape) {
  case SHAPE_CROSS: {
    TuftSpec sp = tuft_spec(bi->tile[FACE_YP]);
    float h = sp.h * 1.22f; /* tallest blade a tuft can throw */
    if (h > 1.0f) h = 1.0f;
    out[n][0] = 0.05f; out[n][1] = 0.95f;
    out[n][2] = 0.0f;  out[n][3] = h;
    out[n][4] = 0.05f; out[n][5] = 0.95f;
    return ++n;
  }
  case SHAPE_TORCH: {
    TorchSpec sp = torch_spec(bi->tile[FACE_YP]);
    out[n][0] = 0.5f - sp.hw; out[n][1] = 0.5f + sp.hw;
    out[n][2] = 0.0f;         out[n][3] = sp.body_h;
    out[n][4] = 0.5f - sp.hw; out[n][5] = 0.5f + sp.hw;
    ++n;
    out[n][0] = 0.5f - sp.fw; out[n][1] = 0.5f + sp.fw;
    out[n][2] = sp.f0;        out[n][3] = sp.f1;
    out[n][4] = 0.5f - sp.fw; out[n][5] = 0.5f + sp.fw;
    return ++n;
  }
  case SHAPE_PANE: {
    bool connX = world_get(w, x + 1, y, z) == self || world_get(w, x - 1, y, z) == self;
    bool connZ = world_get(w, x, y, z + 1) == self || world_get(w, x, y, z - 1) == self;
    bool thinZ = connX || !connZ;
    float t0 = 0.5f - PANE_T * 0.5f, t1 = 0.5f + PANE_T * 0.5f;
    if (thinZ) {
      out[n][0] = 0; out[n][1] = 1; out[n][2] = 0; out[n][3] = 1;
      out[n][4] = t0; out[n][5] = t1;
    } else {
      out[n][0] = t0; out[n][1] = t1; out[n][2] = 0; out[n][3] = 1;
      out[n][4] = 0; out[n][5] = 1;
    }
    return ++n;
  }
  case SHAPE_STAIR: {
    int rise = world_stair_rise(w, x, y, z, self);
    out[n][0] = 0; out[n][1] = 1; out[n][2] = 0; out[n][3] = SLAB_H;
    out[n][4] = 0; out[n][5] = 1;
    ++n;
    if (rise == FACE_XP) {
      out[n][0] = 0.5f; out[n][1] = 1.0f;
    } else if (rise == FACE_XM) {
      out[n][0] = 0.0f; out[n][1] = 0.5f;
    } else {
      out[n][0] = 0.0f; out[n][1] = 1.0f;
    }
    if (rise == FACE_ZP) {
      out[n][4] = 0.5f; out[n][5] = 1.0f;
    } else if (rise == FACE_ZM) {
      out[n][4] = 0.0f; out[n][5] = 0.5f;
    } else {
      out[n][4] = 0.0f; out[n][5] = 1.0f;
    }
    out[n][2] = SLAB_H; out[n][3] = 1.0f;
    return ++n;
  }
  case SHAPE_FENCE: {
    float p0 = 0.5f - POST_W * 0.5f, p1 = 0.5f + POST_W * 0.5f;
    float r0 = 0.5f - RAIL_T * 0.5f, r1 = 0.5f + RAIL_T * 0.5f;
    out[n][0] = p0; out[n][1] = p1; out[n][2] = 0; out[n][3] = 1;
    out[n][4] = p0; out[n][5] = p1;
    ++n;
    static const float bands[2] = {RAIL_LO, RAIL_HI};
    for (int s = 0; s < 4 && n + 2 <= SHAPE_BOUNDS_MAX; ++s) {
      int f = sides[s];
      Block nb = world_get(w, x + face_delta[f][0], y, z + face_delta[f][2]);
      if (!(nb == self || k_blocks[nb].solid)) continue;
      for (int bnd = 0; bnd < 2; ++bnd) {
        if (f == FACE_XP) {
          out[n][0] = p1; out[n][1] = 1; out[n][4] = r0; out[n][5] = r1;
        } else if (f == FACE_XM) {
          out[n][0] = 0; out[n][1] = p0; out[n][4] = r0; out[n][5] = r1;
        } else if (f == FACE_ZP) {
          out[n][0] = r0; out[n][1] = r1; out[n][4] = p1; out[n][5] = 1;
        } else {
          out[n][0] = r0; out[n][1] = r1; out[n][4] = 0; out[n][5] = p0;
        }
        out[n][2] = bands[bnd]; out[n][3] = bands[bnd] + RAIL_T;
        ++n;
      }
    }
    return n;
  }
  case SHAPE_VINE: {
    for (int s = 0; s < 4 && n < SHAPE_BOUNDS_MAX; ++s) {
      int f = sides[s];
      Block nb = world_get(w, x + face_delta[f][0], y, z + face_delta[f][2]);
      if (nb == self || !k_blocks[nb].solid) continue;
      /* the strand quad lies on the host face, nudged off it by 0.04 */
      if (f == FACE_XP) { out[n][0] = 0.96f; out[n][1] = 1.0f; }
      else if (f == FACE_XM) { out[n][0] = 0.0f; out[n][1] = 0.04f; }
      else { out[n][0] = 0.0f; out[n][1] = 1.0f; }
      if (f == FACE_ZP) { out[n][4] = 0.96f; out[n][5] = 1.0f; }
      else if (f == FACE_ZM) { out[n][4] = 0.0f; out[n][5] = 0.04f; }
      else { out[n][4] = 0.0f; out[n][5] = 1.0f; }
      out[n][2] = 0.0f; out[n][3] = 1.0f;
      ++n;
    }
    if (n == 0) { /* nothing to hang on: still show something to target */
      out[n][0] = 0.1f; out[n][1] = 0.9f; out[n][2] = 0; out[n][3] = 1;
      out[n][4] = 0.1f; out[n][5] = 0.9f;
      ++n;
    }
    return n;
  }
  case SHAPE_POT:
    out[n][0] = 0.5f - POT_R; out[n][1] = 0.5f + POT_R;
    out[n][2] = 0.0f;         out[n][3] = POT_H;
    out[n][4] = 0.5f - POT_R; out[n][5] = 0.5f + POT_R;
    return ++n;
  case SHAPE_WALL:
    out[n][0] = 0.22f; out[n][1] = 0.78f; out[n][2] = 0;    out[n][3] = 0.82f;
    out[n][4] = 0.22f; out[n][5] = 0.78f;
    ++n;
    out[n][0] = 0.12f; out[n][1] = 0.88f; out[n][2] = 0.82f; out[n][3] = 1.0f;
    out[n][4] = 0.12f; out[n][5] = 0.88f;
    return ++n;
  case SHAPE_PILLAR:
    out[n][0] = 0.25f; out[n][1] = 0.75f; out[n][2] = 0;    out[n][3] = 0.88f;
    out[n][4] = 0.25f; out[n][5] = 0.75f;
    ++n;
    out[n][0] = 0.15f; out[n][1] = 0.85f; out[n][2] = 0.88f; out[n][3] = 1.0f;
    out[n][4] = 0.15f; out[n][5] = 0.85f;
    return ++n;
  case SHAPE_GATE: {
    bool open = self == BLK_GATE_OPEN;
    bool ax = orient_along_x(w, x, y, z);
    if (!open) {
      if (ax) { out[n][0] = 0.05f; out[n][1] = 0.95f; out[n][4] = 0.44f; out[n][5] = 0.56f; }
      else    { out[n][0] = 0.44f; out[n][1] = 0.56f; out[n][4] = 0.05f; out[n][5] = 0.95f; }
    } else if (ax) {
      out[n][0] = 0.08f; out[n][1] = 0.16f; out[n][4] = 0.1f; out[n][5] = 0.9f;
    } else {
      out[n][0] = 0.1f; out[n][1] = 0.9f; out[n][4] = 0.08f; out[n][5] = 0.16f;
    }
    out[n][2] = 0; out[n][3] = 0.85f;
    return ++n;
  }
  case SHAPE_DOOR: {
    bool open = self == BLK_DOOR_OPEN;
    bool ax = orient_along_x(w, x, y, z);
    if (!open) {
      if (ax) { out[n][0] = 0.02f; out[n][1] = 0.98f; out[n][4] = 0.44f; out[n][5] = 0.56f; }
      else    { out[n][0] = 0.44f; out[n][1] = 0.56f; out[n][4] = 0.02f; out[n][5] = 0.98f; }
    } else if (ax) {
      out[n][0] = 0.08f; out[n][1] = 0.22f; out[n][4] = 0.05f; out[n][5] = 0.95f;
    } else {
      out[n][0] = 0.05f; out[n][1] = 0.95f; out[n][4] = 0.08f; out[n][5] = 0.22f;
    }
    out[n][2] = 0; out[n][3] = 1.0f;
    return ++n;
  }
  case SHAPE_LAMP:
    if (self == BLK_HANGING_LANTERN) {
      out[n][0] = 0.47f; out[n][1] = 0.53f; out[n][2] = 0.72f; out[n][3] = 1.0f;
      out[n][4] = 0.47f; out[n][5] = 0.53f;
      ++n;
      out[n][0] = 0.30f; out[n][1] = 0.70f; out[n][2] = 0.28f; out[n][3] = 0.72f;
      out[n][4] = 0.30f; out[n][5] = 0.70f;
      return ++n;
    }
    if (self == BLK_STREET_LAMP) {
      out[n][0] = 0.45f; out[n][1] = 0.55f; out[n][2] = 0;    out[n][3] = 0.78f;
      out[n][4] = 0.45f; out[n][5] = 0.55f;
      ++n;
      out[n][0] = 0.28f; out[n][1] = 0.72f; out[n][2] = 0.78f; out[n][3] = 1.0f;
      out[n][4] = 0.28f; out[n][5] = 0.72f;
      return ++n;
    }
    out[n][0] = 0.30f; out[n][1] = 0.70f; out[n][2] = 0;    out[n][3] = 0.08f;
    out[n][4] = 0.30f; out[n][5] = 0.70f;
    ++n;
    out[n][0] = 0.26f; out[n][1] = 0.74f; out[n][2] = 0.08f; out[n][3] = 0.72f;
    out[n][4] = 0.26f; out[n][5] = 0.74f;
    return ++n;
  case SHAPE_CARPET:
    out[n][0] = 0; out[n][1] = 1; out[n][2] = 0; out[n][3] = 0.08f;
    out[n][4] = 0; out[n][5] = 1;
    return ++n;
  case SHAPE_PAINT: {
    int f = FACE_ZP;
    for (int si = 0; si < 4; ++si) {
      Block nb = world_get(w, x + face_delta[sides[si]][0], y, z + face_delta[sides[si]][2]);
      if (nb != self && k_blocks[nb].solid) { f = sides[si]; break; }
    }
    if (f == FACE_XP || f == FACE_XM) {
      out[n][0] = f == FACE_XP ? 0.94f : 0.02f;
      out[n][1] = f == FACE_XP ? 0.98f : 0.06f;
      out[n][4] = 0.06f; out[n][5] = 0.94f;
    } else {
      out[n][0] = 0.06f; out[n][1] = 0.94f;
      out[n][4] = f == FACE_ZP ? 0.94f : 0.02f;
      out[n][5] = f == FACE_ZP ? 0.98f : 0.06f;
    }
    out[n][2] = 0.06f; out[n][3] = 0.94f;
    return ++n;
  }
  default: /* FULL and anything new: the whole cell */
    out[n][0] = 0; out[n][1] = 1; out[n][2] = 0; out[n][3] = 1;
    out[n][4] = 0; out[n][5] = 1;
    return ++n;
  }
}

/* --------------------------------------------------------------- chunk */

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
        const BlockInfo *bi = &k_blocks[self];
        MeshList *dst = bi->liquid ? &out->water : (bi->blend ? &out->glass : &out->solid);
        bool flat = bi->liquid || bi->blend;

        if (bi->shape != SHAPE_FULL) {
          bool ok = true;
          switch (bi->shape) {
          case SHAPE_SLAB:
            ok = mesh_slab(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_CROSS:
            ok = mesh_tuft(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_TORCH:
            ok = mesh_torch(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_PANE:
            ok = mesh_pane(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_STAIR:
            ok = mesh_stair(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_FENCE:
            ok = mesh_fence(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_VINE:
            ok = mesh_vine(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_POT:
            ok = mesh_pot(dst, lx, y, lz, self);
            break;
          case SHAPE_GATE:
            ok = mesh_gate(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_DOOR:
            ok = mesh_door(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_WALL:
            ok = mesh_wall(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_PILLAR:
            ok = mesh_pillar(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_LAMP:
            ok = mesh_lamp(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_CARPET:
            ok = mesh_carpet(w, dst, wx, y, wz, lx, lz, self);
            break;
          case SHAPE_PAINT:
            ok = mesh_paint(w, dst, wx, y, wz, lx, lz, self);
            break;
          default:
            break;
          }
          if (!ok) return false;
          if (y < out->min_y) out->min_y = y;
          if (y + 1 > out->max_y) out->max_y = y + 1;
          continue;
        }

        float top_h = 1.0f;
        if (bi->liquid) {
          if (world_get(w, wx, y + 1, wz) == BLK_WATER) top_h = 1.0f;
          else top_h = WATER_TOP;
        }

        for (int f = 0; f < FACE_COUNT; ++f) {
          if (f == FACE_YM && y == 0) continue; /* bedrock bottom is never seen */
          Block nb = world_get(w, wx + face_delta[f][0], y + face_delta[f][1],
                               wz + face_delta[f][2]);
          if (!should_emit(self, nb)) continue;

          int tile = bi->tile[f];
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
            int ao = flat ? 3 : corner_ao(w, wx, y, wz, f, k);
            mv->shade = bi->emit ? 1.0f : face_shade[f] * ao_shade[ao];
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
  return out->solid.icount > 0 || out->glass.icount > 0 || out->water.icount > 0;
}