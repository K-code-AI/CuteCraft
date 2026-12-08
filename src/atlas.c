#include "atlas.h"

_Static_assert(TL_TILE_COUNT <= ATLAS_GRID * ATLAS_GRID, "atlas is full");
#include "font.h"
#include "util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- painting */

typedef struct {
  uint8_t *img; /* ATLAS_PX * ATLAS_PX * 4 */
  int tile;
} T;

static void tpx(T t, int x, int y, int r, int g, int b, int a) {
  if (x < 0 || y < 0 || x >= ATLAS_TILE || y >= ATLAS_TILE) return;
  int ox = (t.tile % ATLAS_GRID) * ATLAS_TILE;
  int oy = (t.tile / ATLAS_GRID) * ATLAS_TILE;
  uint8_t *p = t.img + ((size_t)(oy + y) * ATLAS_PX + (ox + x)) * 4;
  p[0] = (uint8_t)fox_clampi(r, 0, 255);
  p[1] = (uint8_t)fox_clampi(g, 0, 255);
  p[2] = (uint8_t)fox_clampi(b, 0, 255);
  p[3] = (uint8_t)fox_clampi(a, 0, 255);
}

static void tfill(T t, int r, int g, int b, int a) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) tpx(t, x, y, r, g, b, a);
}

/* per-pixel pseudo-random in [-amount, +amount] applied to every channel */
static int jitter(int x, int y, int tile, int amount) {
  float n = fox_hashf(x, y, tile, 0x51ab7eu);
  return (int)((n - 0.5f) * 2.0f * (float)amount);
}

static void tgrain(T t, int r, int g, int b, int amount) {
  for (int y = 0; y < ATLAS_TILE; ++y) {
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int j = jitter(x, y, t.tile, amount);
      tpx(t, x, y, r + j, g + j, b + j, 255);
    }
  }
}

static void speckles(T t, int count, int r, int g, int b, int sz, int seed) {
  FoxRng rng;
  rng_seed(&rng, (uint64_t)t.tile * 1315423911u + (uint64_t)seed);
  for (int i = 0; i < count; ++i) {
    int x = rng_below(&rng, ATLAS_TILE);
    int y = rng_below(&rng, ATLAS_TILE);
    int w = 1 + rng_below(&rng, sz);
    int h = 1 + rng_below(&rng, sz);
    int j = rng_below(&rng, 18) - 9;
    for (int dy = 0; dy < h; ++dy)
      for (int dx = 0; dx < w; ++dx) tpx(t, x + dx, y + dy, r + j, g + j, b + j, 255);
  }
}

static void paint_color(T t, int r, int g, int b) {
  tgrain(t, r, g, b, 10);
  /* faint brick-ish seams so large colour walls do not look flat */
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      if (y % 16 == 0 || (x + ((y / 16) & 1) * 8) % 16 == 0) {
        int j = jitter(x, y, t.tile, 4);
        tpx(t, x, y, r - 16 + j, g - 16 + j, b - 16 + j, 255);
      }
    }
  speckles(t, 14, r + 18, g + 18, b + 18, 2, 3);
}

/* Concrete: matte and even - a fine grain and a few flecks, no brick seams,
   so it reads as a cast material next to the painted colour blocks. */
static void paint_concrete(T t, int r, int g, int b) {
  tgrain(t, r, g, b, 6);
  speckles(t, 6, r - 14, g - 14, b - 14, 2, 7);
  speckles(t, 4, r + 12, g + 12, b + 12, 1, 11);
}

static void paint_grass_top(T t) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int n = jitter(x, y, t.tile, 16);
      int blade = ((x * 7 + y * 13 + (int)(fox_hashf(x, y, 0, 99u) * 6.0f)) % 11 == 0) ? 14 : 0;
      tpx(t, x, y, 92 + n + blade, 168 + n + blade, 62 + n / 2, 255);
    }
  speckles(t, 22, 112, 190, 76, 2, 7);
  speckles(t, 10, 72, 138, 50, 2, 11);
}

static void paint_grass_side(T t) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int n = jitter(x, y, t.tile, 12);
      int edge = 6 + (int)(fox_hashf(x, 0, 0, 4242u) * 5.0f); /* ragged lip */
      if (y < edge) {
        int blade = (y > edge - 3) ? -18 : 0;
        tpx(t, x, y, 92 + n, 168 + n + blade, 62 + n / 2, 255);
      } else {
        tpx(t, x, y, 134 + n, 96 + n, 62 + n / 2, 255);
      }
    }
  speckles(t, 14, 112, 78, 50, 2, 5);
}

static void paint_dirt(T t) {
  tgrain(t, 134, 96, 62, 14);
  speckles(t, 26, 110, 76, 48, 3, 13);
  speckles(t, 12, 152, 112, 74, 2, 17);
}

static void paint_log_side_c(T t, int r, int g, int b) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int stripe = (int)(fox_hashf(x / 4, 0, 0, 777u) * 30.0f) - 15;
      int n = jitter(x, y, t.tile, 6);
      int break_row = (y + (int)(fox_hashf(x / 4, 0, 0, 31u) * 9.0f)) % 13 == 0 ? -22 : 0;
      tpx(t, x, y, r + stripe + n + break_row, g + stripe * 3 / 4 + n + break_row,
          b + stripe / 2 + n + break_row, 255);
    }
  speckles(t, 10, r - 30, g - 22, b - 14, 2, 23);
}

static void paint_log_side(T t) { paint_log_side_c(t, 108, 76, 46); }

static void paint_log_top_c(T t, int rim[3], int core[3]) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      float dx = (float)x - 15.5f, dy = (float)y - 15.5f;
      float d = sqrtf(dx * dx + dy * dy);
      int n = jitter(x, y, t.tile, 6);
      if (d > 14.5f) {
        tpx(t, x, y, rim[0] + n, rim[1] + n, rim[2] + n, 255); /* bark rim */
      } else {
        int ring = ((int)(d + fox_hashf(x, y, 0, 5u) * 0.9f) % 3 == 0) ? -20 : 0;
        tpx(t, x, y, core[0] + n + ring, core[1] + n + ring, core[2] + n + ring, 255);
      }
    }
}

static void paint_log_top(T t) {
  int rim[3] = {100, 70, 42}, core[3] = {178, 140, 94};
  paint_log_top_c(t, rim, core);
}

static void paint_plank_c(T t, int r, int g, int b) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int board = y / 8;
      int seam = (y % 8 == 0) ? -46 : 0;
      int grain = (((x + board * 5) * 3 + y) % 17 == 0) ? -12 : 0;
      int n = jitter(x, y, t.tile, 7);
      tpx(t, x, y, r + n + seam + grain, g + n + seam + grain, b + n + seam * 3 / 4 + grain, 255);
    }
  /* a knot on the second board */
  for (int y = 9; y < 15; ++y)
    for (int x = 20; x < 26; ++x) {
      float dx = (float)x - 23.0f, dy = (float)y - 12.0f;
      if (dx * dx + dy * dy < 6.0f) tpx(t, x, y, r - 38, g - 34, b - 24, 255);
    }
}

static void paint_plank(T t) { paint_plank_c(t, 176, 134, 86); }

/* Glass: a solid frame around a see-through centre, plus one diagonal shine
 * streak. Stains are the same recipe with a coloured body; alpha is what the
 * blended pass multiplies, so the frame stays nearly solid and the body
 * does not. */
static void paint_glass_c(T t, int r, int g, int b, int a) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int edge = (x < 2 || x >= ATLAS_TILE - 2 || y < 2 || y >= ATLAS_TILE - 2) ? 1 : 0;
      int n = jitter(x, y, t.tile, 3);
      if (edge) {
        tpx(t, x, y, fox_clampi(r + 70 + n, 0, 255), fox_clampi(g + 70 + n, 0, 255),
            fox_clampi(b + 70 + n, 0, 255), 235);
      } else {
        int shine = ((x + y * 2) % 29 < 2) ? 60 : 0;
        tpx(t, x, y, fox_clampi(r + shine + n, 0, 255), fox_clampi(g + shine + n, 0, 255),
            fox_clampi(b + shine + n, 0, 255), fox_clampi(a + shine, 0, 255));
      }
    }
}

/* Vegetation sprites: transparent background, alpha-tested at draw time.
 * One painter, twelve recipes, all cheap pixel loops. */
/* One grass blade: a two-pixel stem that leans as it climbs, darker on the
 * shaded side and lighter at the tip, so a tuft of them reads as volume
 * rather than a scratch. */
static void paint_blade(T t, int cx, int h, int lean, int r, int g, int b) {
  for (int y = 0; y < h; ++y) {
    int shade = (y * 20) / h; /* 0 at the base, ~20 near the tip */
    int xx = cx + (y > h / 3 ? lean * (y - h / 3) / (h - h / 3) : 0);
    tpx(t, xx, ATLAS_TILE - 1 - y, r - 14 + shade, g - 14 + shade, b - 10 + shade / 2, 255);
    tpx(t, xx + 1, ATLAS_TILE - 1 - y, r - 30 + shade, g - 26 + shade, b - 22 + shade / 2, 255);
  }
  tpx(t, cx + lean, ATLAS_TILE - h, r + 26, g + 44, b + 18, 255); /* lit tip */
}

/* Centre pixel of vertical strip s of n across the tile: the mesher gives
 * each blade one strip, so the motifs below must sit in the middle of theirs. */
#define STRIP_C(s, n) ((int)(((s) + 0.5f) * ATLAS_TILE / (n) + 0.5f))

static void paint_veg(T t, int kind) {
  tfill(t, 0, 0, 0, 0);
  switch (kind) {
  case 0: { /* short grass: five blades, one per strip */
    static const int pal[3][3] = {{70, 116, 48}, {88, 136, 56}, {56, 98, 42}};
    for (int s = 0; s < 5; ++s) {
      int h = 12 + ((s * 5) % 7);
      paint_blade(t, STRIP_C(s, 5), h, (s & 1) ? 1 : -1,
                  pal[s % 3][0], pal[s % 3][1], pal[s % 3][2]);
    }
    break;
  }
  case 1: { /* tall grass: six taller blades with a stronger lean */
    static const int pal[3][3] = {{74, 122, 50}, {96, 148, 62}, {58, 102, 44}};
    for (int s = 0; s < 6; ++s) {
      int h = 19 + ((s * 7) % 9);
      paint_blade(t, STRIP_C(s, 6), h, (s & 1) ? 2 : -2,
                  pal[s % 3][0], pal[s % 3][1], pal[s % 3][2]);
    }
    break;
  }
  case 2: { /* fern: three fronds with paired leaflets, kept inside the tile */
    static const int fx[3] = {7, 16, 25};
    for (int f = 0; f < 3; ++f) {
      int cx = fx[f], h = 26 - f * 3;
      for (int y = 0; y < h; ++y) {
        int py = ATLAS_TILE - 1 - y;
        tpx(t, cx, py, 64, 104, 48, 255); /* stem */
        if (y > 2 && y < h - 3 && (y & 1)) {
          int w = 1 + (y < h / 2 ? y / 4 : (h - y) / 4);
          if (w > 4) w = 4;
          tpx(t, cx - w, py, 88, 136, 56, 255);
          tpx(t, cx + w, py, 88, 136, 56, 255);
          if (y < h / 2) { /* second, shorter pair of leaflets */
            tpx(t, cx - 1, py, 72, 116, 50, 255);
            tpx(t, cx + 1, py, 72, 116, 50, 255);
          }
        }
      }
      tpx(t, cx, ATLAS_TILE - h, 126, 176, 84, 255); /* lit tip */
    }
    break;
  }
  case 3: { /* bush: three round leaf clumps, ragged and two-toned */
    static const int cx3[3] = {7, 16, 25};
    for (int c = 0; c < 3; ++c) {
      int cx = cx3[c];
      for (int y = 8; y < 31; ++y)
        for (int x = cx - 7; x <= cx + 7; ++x) {
          int dx = x - cx, dy = y - 19;
          if (dx * dx * 100 + dy * dy * 49 > 4900) continue;
          if (fox_hashf(x, y, c, 0x77u) < 0.14f) continue;
          int top = y < 14;
          tpx(t, x, y, top ? 126 : 56, top ? 176 : 98, top ? 84 : 42, 255);
        }
    }
    break;
  }
  case 4:
  case 5: { /* small flowers: stemmed blossom with petal bulges */
    int pr = (kind == 4) ? 202 : 232, pg = (kind == 4) ? 46 : 186, pb = (kind == 4) ? 48 : 44;
    int cr = (kind == 4) ? 240 : 120, cg = (kind == 4) ? 198 : 82, cb = (kind == 4) ? 64 : 30;
    for (int y = 16; y < 31; ++y) {
      tpx(t, 15, y, 66, 118, 50, 255);
      tpx(t, 16, y, 84, 140, 60, 255);
    }
    tpx(t, 13, 24, 74, 130, 56, 255);
    tpx(t, 14, 23, 92, 150, 66, 255); /* left leaf */
    tpx(t, 18, 20, 74, 130, 56, 255);
    tpx(t, 17, 19, 92, 150, 66, 255); /* right leaf */
    for (int dy = -6; dy <= 6; ++dy)
      for (int dx = -6; dx <= 6; ++dx) {
        int d = dx * dx + dy * dy;
        if (d > 36) continue;
        if (d > 28 && ((dx + dy) & 1)) continue; /* ragged petal edge */
        int core = d <= 4;
        int j = jitter(dx, dy, t.tile, 10);
        tpx(t, 16 + dx, 12 + dy, core ? cr : pr + j, core ? cg : pg + j, core ? cb : pb + j, 255);
      }
    break;
  }
  case 6: { /* tall flower: a bud spike on a long stem */
    for (int y = 8; y < 31; ++y) {
      tpx(t, 15, y, 66, 118, 50, 255);
      tpx(t, 16, y, 84, 140, 60, 255);
    }
    tpx(t, 13, 22, 74, 130, 56, 255);
    tpx(t, 14, 21, 92, 150, 66, 255);
    tpx(t, 18, 17, 74, 130, 56, 255);
    tpx(t, 17, 16, 92, 150, 66, 255);
    for (int k = 0; k < 6; ++k) { /* overlapping bud scales */
      int y = 8 + k, w = (k < 3) ? k + 1 : 6 - k;
      for (int x = 16 - w; x <= 16 + w; ++x) {
        int j = jitter(x, y, t.tile, 12);
        tpx(t, x, y, 214 + j, 84 + j, 40 + j / 2, 255);
        tpx(t, x, y + 1, 178 + j, 62 + j, 32 + j / 2, 255);
      }
    }
    tpx(t, 16, 6, 240, 150, 70, 255);
    tpx(t, 15, 7, 236, 130, 60, 255);
    tpx(t, 17, 7, 236, 130, 60, 255);
    break;
  }
  case 7:
  case 8: { /* mushrooms: domed cap with spots on a thick stem */
    int cr = (kind == 7) ? 190 : 142, cg = (kind == 7) ? 50 : 104, cb = (kind == 7) ? 48 : 70;
    static const int hw[9] = {2, 4, 6, 7, 8, 8, 7, 6, 3}; /* cap rows, top down */
    for (int k = 0; k < 9; ++k) {
      int y = 14 + k, w = hw[k];
      for (int x = 16 - w; x <= 16 + w; ++x) {
        int j = jitter(x, y, t.tile, 10);
        int under = y >= 21;
        tpx(t, x, y, under ? cr - 40 + j : cr + j, under ? cg - 12 + j : cg + j,
            under ? cb - 10 + j : cb + j, 255);
      }
    }
    tpx(t, 12, 18, 240, 236, 228, 255);
    tpx(t, 20, 17, 240, 236, 228, 255);
    tpx(t, 16, 16, 240, 236, 228, 255); /* spots */
    for (int y = 23; y < 31; ++y) {
      tpx(t, 15, y, 222, 212, 194, 255);
      tpx(t, 16, y, 198, 188, 170, 255);
    }
    break;
  }
  case 9: { /* sapling: thin trunk with three leaf clumps */
    for (int y = 18; y < 31; ++y) {
      tpx(t, 15, y, 96, 66, 40, 255);
      tpx(t, 16, y, 116, 82, 50, 255);
    }
    static const int cl[3][2] = {{10, 14}, {22, 16}, {16, 9}};
    for (int c = 0; c < 3; ++c) {
      int cx = cl[c][0], cy = cl[c][1];
      for (int y = cy - 4; y <= cy + 4; ++y)
        for (int x = cx - 4; x <= cx + 4; ++x) {
          if ((x - cx) * (x - cx) + (y - cy) * (y - cy) > 16) continue;
          if (fox_hashf(x, y, c, 0x31u) < 0.12f) continue;
          int top = y <= cy - 2;
          tpx(t, x, y, top ? 126 : 72, top ? 176 : 120, top ? 84 : 52, 255);
        }
    }
    break;
  }
  case 10: /* vine: hanging strands with side leaves */
    for (int s = 0; s < 3; ++s) {
      int x = 7 + s * 8;
      for (int y = 0; y < ATLAS_TILE; ++y) {
        int xx = x + ((y / 4) & 1);
        tpx(t, xx, y, 64, 104, 48, 255);
        if ((y & 3) == 1)
          tpx(t, fox_clampi(xx + ((s & 1) ? 1 : -1), 0, 31), y, 88, 148, 56, 255);
      }
    }
    break;
  case 11: { /* flower pot: rim, soil and a shaded clay body */
    for (int y = 0; y < ATLAS_TILE; ++y)
      for (int x = 0; x < ATLAS_TILE; ++x) {
        int j = jitter(x, y, t.tile, 10);
        int r = 172, g = 96, b = 60;
        if (y < 3) { r += 26; g += 16; b += 10; } /* lit rim */
        else if (y < 6) { r -= 90; g -= 60; b -= 30; } /* soil in the mouth */
        else if (y > 27) { r -= 26; g -= 16; b -= 10; } /* damp foot ring */
        if ((y % 6) == 0 && y >= 7) { r -= 14; g -= 10; b -= 6; } /* wheel rings */
        if (x < 2) { r += 18; g += 12; b += 8; } /* light from the left */
        else if (x > 29) { r -= 20; g -= 12; b -= 8; }
        tpx(t, x, y, r + j, g + j, b + j / 2, 255);
      }
    for (int x = 3; x < 29; ++x) { /* soil clods under the rim line */
      if (fox_hashf(x, 5, 0, 0x51u) < 0.4f)
        tpx(t, x, 5, 70 + (int)(fox_hashf(x, 9, 0, 0x52u) * 30), 48, 30, 255);
    }
    break;
  }
  }
}

static void paint_leaves_c(T t, int r, int g, int b) {
  /* clusters of green blobs with transparent gaps between them */
  tfill(t, 0, 0, 0, 0);
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      float n = fox_hashf(x / 3, y / 3, 0, 1234u) * 0.5f + fox_hashf(x, y, 0, 991u) * 0.5f;
      if (n < 0.34f) continue; /* hole */
      int dark = (n < 0.5f) ? -26 : 0;
      int j = jitter(x, y, t.tile, 12);
      tpx(t, x, y, r + j + dark, g + j + dark, b + j / 2 + dark, 255);
    }
  speckles(t, 16, fox_clampi(r + 20, 0, 255), fox_clampi(g + 20, 0, 255),
           fox_clampi(b + 12, 0, 255), 2, 29);
}

static void paint_leaves(T t) { paint_leaves_c(t, 58, 132, 52); }

/* Cactus: green flesh with a darker rib down every eighth column and pale
 * prickles between them, so the block reads as spiny from a distance. */
static void paint_cactus(T t) {
  tfill(t, 58, 128, 62, 255);
  for (int x = 0; x < ATLAS_TILE; ++x)
    if (x % 8 == 3)
      for (int y = 0; y < ATLAS_TILE; ++y) tpx(t, x, y, 40, 98, 46, 255);
  speckles(t, 26, 150, 190, 120, 1, 7);
}

/* Ice: pale blue with white cracks running diagonally and a few darker
 * pockets, so a frozen lake reads as frozen from across the water. */
static void paint_ice(T t) {
  tfill(t, 156, 198, 230, 255);
  for (int i = 0; i < 5; ++i) {
    int x0 = (i * 7 + 3) % ATLAS_TILE, y0 = (i * 11 + 5) % ATLAS_TILE;
    for (int k = 0; k < 10; ++k)
      tpx(t, (x0 + k) % ATLAS_TILE, (y0 + k * 2) % ATLAS_TILE, 222, 240, 252, 255);
  }
  speckles(t, 18, 120, 160, 200, 1, 13);
}

/* Bamboo: two culms with node rings on a transparent card, drawn like the
 * cross sprites so the icon and the world body agree. */
static void paint_bamboo(T t) {
  tfill(t, 0, 0, 0, 0);
  for (int x = 6; x < 12; ++x)
    for (int y = 0; y < ATLAS_TILE; ++y) tpx(t, x, y, 96, 168, 62, 255);
  for (int x = 20; x < 26; ++x)
    for (int y = 0; y < ATLAS_TILE; ++y) tpx(t, x, y, 78, 148, 54, 255);
  for (int y = 5; y < ATLAS_TILE; y += 9) {
    for (int x = 6; x < 12; ++x) tpx(t, x, y, 140, 196, 92, 255);
    for (int x = 20; x < 26; ++x) tpx(t, x, y, 120, 176, 80, 255);
  }
}

static void paint_stone(T t) {
  tgrain(t, 136, 136, 142, 12);
  speckles(t, 18, 118, 118, 124, 3, 31);
  speckles(t, 8, 154, 154, 160, 2, 37);
}

static void paint_cobble(T t) {
  tfill(t, 86, 86, 92, 255); /* mortar */
  for (int by = 0; by < 4; ++by) {
    for (int bx = 0; bx < 4; ++bx) {
      int ox = bx * 8 + (int)(fox_hashf(bx, by, 0, 61u) * 2.0f);
      int oy = by * 8 + (int)(fox_hashf(bx, by, 0, 71u) * 2.0f);
      int tone = 128 + (int)(fox_hashf(bx, by, 0, 83u) * 34.0f);
      for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 7; ++x) {
          float dx = (float)x - 3.0f, dy = (float)y - 3.0f;
          if (dx * dx + dy * dy > 11.5f) continue;
          int j = jitter(x + ox, y + oy, t.tile, 9);
          int hi = (x + y < 5) ? 12 : -8;
          tpx(t, ox + x, oy + y, tone + j + hi, tone + j + hi, tone + 6 + j + hi, 255);
        }
    }
  }
}

static void paint_slate(T t) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int band = (y / 5) % 2 ? 10 : -10;
      int crack = ((x + y * 2) % 23 == 0) ? -18 : 0;
      int n = jitter(x, y, t.tile, 7);
      tpx(t, x, y, 86 + band + n + crack, 92 + band + n + crack, 102 + band + n + crack, 255);
    }
}

static void paint_sand(T t) {
  tgrain(t, 222, 206, 158, 8);
  speckles(t, 20, 236, 222, 178, 1, 41);
  speckles(t, 10, 196, 178, 132, 1, 43);
}

/* Building materials: banded sandstone, marble veining, brick courses,
 * moss creep and snow flecks, all cheap hash noise. */
static void paint_mats(T t, int kind) {
  for (int y = 0; y < ATLAS_TILE; ++y) {
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int j = jitter(x, y, t.tile, 6);
      int r = 0, g = 0, b = 0;
      switch (kind) {
      case 0: { /* sandstone: pale bands */
        int band = (y % 8 == 3 || y % 8 == 6) ? -22 : 0;
        r = 218 + j + band; g = 206 + j + band; b = 160 + j / 2 + band;
        break;
      }
      case 1: { /* red sandstone */
        int band = (y % 8 == 3 || y % 8 == 6) ? -24 : 0;
        r = 196 + j + band; g = 118 + j + band; b = 64 + j / 2 + band;
        break;
      }
      case 2: { /* terracotta: fired clay with tool marks */
        int mark = (y % 4 == 0) ? -8 : 0;
        r = 162 + j + mark; g = 98 + j + mark; b = 76 + j / 2 + mark;
        break;
      }
      case 3: { /* marble: white with grey veining */
        r = 232 + j / 2; g = 233 + j / 2; b = 238 + j / 2;
        if ((x + 2 * y) % 17 < 2 && fox_hashf(x / 4, y / 4, t.tile, 7u) > 0.45f) {
          r = 158; g = 160; b = 170;
        }
        break;
      }
      case 4: { /* polished stone: smooth blocks with thin mortar */
        r = 150 + j / 2; g = 152 + j / 2; b = 156 + j / 2;
        int row = y / 16;
        bool hline = (y % 16 == 0);
        bool vline = (x % 16 == (row % 2 ? 8 : 0));
        if (hline || vline) { r = 116; g = 118; b = 122; }
        break;
      }
      case 5: { /* mossy stone: grey rock with green creep */
        r = 128 + j; g = 130 + j; b = 132 + j;
        if (fox_hashf(x / 3, y / 3, t.tile, 11u) < 0.42f) {
          int k = jitter(x, y, t.tile, 8);
          r = 86 + k; g = 124 + k; b = 66 + k / 2;
        }
        break;
      }
      case 6: { /* mossy bricks */
        bool mortar = (y % 8 == 0);
        bool vert = (x % 16 == (y / 8 % 2 ? 8 : 0));
        if (mortar || vert) { r = 122 + j; g = 122 + j; b = 118 + j; }
        else { r = 152 + j; g = 150 + j; b = 146 + j; }
        if (fox_hashf(x / 4, y / 4, t.tile, 17u) < 0.30f) {
          int k = jitter(x, y, t.tile, 8);
          r = 96 + k; g = 132 + k; b = 74 + k / 2;
        }
        break;
      }
      case 7: { /* cracked bricks */
        bool mortar = (y % 8 == 0);
        bool vert = (x % 16 == (y / 8 % 2 ? 8 : 0));
        if (mortar || vert) { r = 112 + j; g = 112 + j; b = 108 + j; }
        else { r = 142 + j; g = 140 + j; b = 136 + j; }
        if (fox_hashf(x, y, t.tile, 13u) < 0.05f) { r = 70; g = 70; b = 70; }
        break;
      }
      case 8: { /* snow: near white with cold flecks */
        r = 236 + j / 2; g = 240 + j / 2; b = 246 + j / 2;
        if (fox_hashf(x, y, t.tile, 19u) < 0.05f) { r = 206; g = 216; b = 230; }
        break;
      }
      default: { /* clay: pale blue-grey mud */
        r = 162 + j; g = 168 + j; b = 180 + j;
        if (fox_hashf(x, y, t.tile, 23u) < 0.08f) { r = 138; g = 144; b = 156; }
        break;
      }
      }
      tpx(t, x, y, r, g, b, 255);
    }
  }
}


/* Architecture tiles: stone brick, door halves and the gate lattice. */
static void paint_arch(T t, int kind) {
  if (kind == 0) {
    for (int y = 0; y < ATLAS_TILE; ++y)
      for (int x = 0; x < ATLAS_TILE; ++x) {
        int r = 142, g = 142, b = 146;
        int j = jitter(x, y, t.tile, 6);
        r += j; g += j; b += j;
        if (y % 8 == 0) {
          r = 94; g = 94; b = 98;
        } else if (x % 16 == ((y / 8) % 2 ? 8 : 0)) {
          r = 94; g = 94; b = 98;
        } else if (fox_hashf(x, y, t.tile, 23u) < 0.06f) {
          r = 118; g = 118; b = 122;
        }
        tpx(t, x, y, r, g, b, 255);
      }
    return;
  }
  if (kind == 1 || kind == 2) {
    for (int y = 0; y < ATLAS_TILE; ++y)
      for (int x = 0; x < ATLAS_TILE; ++x) {
        int r = 156, g = 124, b = 76;
        int j = jitter(x, y, t.tile, 5);
        r += j; g += j; b += j;
        /* planks catch light on one edge so the leaf reads as raised boards */
        if (x % 4 == 0) { r -= 14; g -= 14; b -= 14; }
        if (x % 4 == 1) { r += 10; g += 10; b += 10; }
        if (x == 1 || x == 30 || y == 1 || y == 30) { r = 110; g = 84; b = 50; }
        else if (x == 4 || x == 27 || y == 4 || y == 27) { r = 128; g = 100; b = 62; }
        if (kind == 1) {
          int dx = x - 25, dy = y - 17;
          if (dx * dx + dy * dy <= 5) { r = 70; g = 52; b = 30; }
          if (dx * dx + (dy + 1) * (dy + 1) <= 9 && dy > 0) { r = 120; g = 96; b = 60; }
          if (y == 22 || y == 23) { r -= 10; g -= 10; b -= 10; }
        } else {
          if (x >= 9 && x <= 22 && y >= 5 && y <= 16) {
            if (x == 9 || x == 22 || y == 5 || y == 16) { r = 110; g = 84; b = 50; }
            else if (x == 15 || x == 16 || y == 10) { r = 110; g = 84; b = 50; }
            else { /* sky panes, lighter toward the top */
              r = 132 + (16 - y); g = 158 + (16 - y) / 2; b = 178 + (16 - y) / 2;
            }
          }
          if (y == 17 && x >= 8 && x <= 23) { r -= 16; g -= 16; b -= 16; }
          if (y == 22) { r -= 10; g -= 10; b -= 10; }
        }
        tpx(t, x, y, r, g, b, 255);
      }
    return;
  }
  /* gate: four vertical bars laced with two rails, gaps left transparent */
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      bool bar = (x % 8) < 4;
      bool rail = (y >= 5 && y <= 8) || (y >= 23 && y <= 26);
      if (!bar && !rail) { tpx(t, x, y, 0, 0, 0, 0); continue; }
      int r = 148, g = 116, b = 70;
      int j = jitter(x, y, t.tile, 5);
      r += j; g += j; b += j;
      if (rail) {
        r -= 24; g -= 20; b -= 14;
        if (y == 5 || y == 23) { r += 22; g += 18; b += 12; }
        if (y == 8 || y == 26) { r -= 18; g -= 16; b -= 12; }
      }
      if (bar && x % 8 == 0) { r += 16; g += 14; b += 10; }
      if (bar && x % 8 == 3) { r -= 16; g -= 14; b -= 10; }
      /* bolt heads where the rails cross the bars */
      if (bar && (x % 8 == 1 || x % 8 == 2) && (y == 6 || y == 7 || y == 24 || y == 25)) {
        r -= 34; g -= 28; b -= 20;
      }
      tpx(t, x, y, r, g, b, 255);
    }
}


/* Decoration tiles: torch, candle, lanterns, street lamp, carpet,
 * painting, bookshelf. kind picks the design; alpha 0 stays see-through. */
/* Woven wool rug: one weave pattern, any colour. Kept in its own function
 * so every carpet colour is the same cloth, only the dye changes. */
static void paint_carpet(T t, int r, int g, int b) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      float n = fox_hashf(x, y, t.tile, 313u);
      int rr = r, gg = g, bb = b;
      if (n < 0.14f) { rr += 26; gg += 10; bb += 8; }
      if ((x + y) % 8 == 0) { rr -= 26; gg -= 12; bb -= 10; }
      if (x == 0 || x == 31 || y == 0 || y == 31) { rr -= 40; gg -= 20; bb -= 16; }
      tpx(t, x, y, rr, gg, bb, 255);
    }
}

/* Iron plate: the fitted metal under lamp bodies, poles, chains and caps. */
static void paint_iron(T t) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      float n = fox_hashf(x, y, t.tile, 317u);
      int r = 74, g = 76, b = 82;
      if (x % 4 == 0) { r -= 10; g -= 10; b -= 10; } /* vertical grain */
      if (y == 0 || y == 31) { r -= 18; g -= 18; b -= 18; }
      if (n < 0.1f) { r -= 8; g -= 8; b -= 8; }
      /* bolt heads at a regular pitch */
      if ((x % 10 == 5) && (y % 10 == 5)) { r += 34; g += 34; b += 38; }
      tpx(t, x, y, r, g, b, 255);
    }
}

static void paint_deco(T t, int kind) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int r = 0, g = 0, b = 0, a = 0;
      float n = fox_hashf(x, y, t.tile, 313u);
      if (kind == 0) {
        /* torch: grained stick low, teardrop flame high. The stick column
         * and flame band are the rects mesh_torch samples, so keep them put. */
        if (x >= 14 && x <= 17 && y >= 12) {
          r = 112; g = 82; b = 52; a = 255;
          if (x == 14) { r -= 24; g -= 18; b -= 12; }
          if (x == 17) { r -= 30; g -= 22; b -= 14; }
          if (n < 0.14f) { r -= 16; g -= 12; b -= 8; }
        }
        int fw = (y == 6) ? 0 : (y <= 8) ? 1 : (y <= 10) ? 2 : 1;
        if (y >= 6 && y <= 11 && x >= 15 - fw && x <= 16 + fw) {
          if ((y == 9 || y == 10) && (x == 13 || x == 18) && n < 0.5f) continue;
          r = 252; g = 176; b = 56; a = 255;
          if (x >= 15 && x <= 16 && y >= 7 && y <= 9) { r = 255; g = 226; b = 120; }
        }
      } else if (kind == 1) {
        /* candle: wax body with drips, short wick, teardrop flame */
        if (x >= 12 && x <= 19 && y >= 10) {
          r = 236; g = 230; b = 218; a = 255;
          if (n < 0.08f) { r -= 14; g -= 14; b -= 12; }
          if (x == 12) { r -= 24; g -= 24; b -= 22; }
          if (x == 19) { r -= 20; g -= 20; b -= 18; }
          if ((x == 13 || x == 18) && n < 0.12f && y < 20) { r += 10; g += 10; b += 10; }
        }
        if (x >= 15 && x <= 16 && y >= 8 && y <= 9) { r = 60; g = 46; b = 34; a = 255; }
        int fw = (y == 3) ? 0 : (y <= 7) ? 1 : 0;
        if (y >= 3 && y <= 8 && x >= 15 - fw && x <= 16 + fw) {
          r = 252; g = 190; b = 70; a = 255;
          if (x >= 15 && x <= 16 && y >= 4 && y <= 6) { r = 255; g = 230; b = 130; }
        }
      } else if (kind == 2) {
        /* lantern: iron cage over a glowing core, painted edge to edge. The
         * tile is mapped onto every face of a closed box, so transparent
         * margins here would show as see-through slits between the sides. */
        int frame = (x <= 1 || x >= 30 || y <= 1 || y >= 30);
        int bar = (x == 6 || x == 7 || x == 24 || x == 25 || x == 15 || x == 16);
        int ring = (y == 3 || y == 28);
        if (frame || bar || ring) {
          r = 62; g = 50; b = 40; a = 255;
          if (n < 0.1f) { r += 10; g += 9; b += 7; }
        } else {
          float dx = (x < 16 ? 16 - x : x - 15) / 9.0f;
          float dy = (y < 16 ? 16 - y : y - 15) / 12.0f;
          float d = (dx + dy) * 0.5f;
          r = 255; g = 214 - (int)(58 * d); b = 128 - (int)(76 * d); a = 255;
          if (n < 0.08f) { g += 8; b += 10; }
        }
      } else if (kind == 3) {
        /* street lamp head: caged glow edge to edge, same reason as the
         * lantern - the head is a closed box face, not a sprite. */
        int frame = (x <= 1 || x >= 30 || y <= 1 || y >= 30);
        int bar = (x == 7 || x == 24 || x == 15 || x == 16);
        int ring = (y == 4 || y == 27);
        if (frame || bar || ring) {
          r = 62; g = 56; b = 50; a = 255;
          if (n < 0.1f) { r += 9; g += 9; b += 8; }
        } else {
          float dx = (x < 16 ? 16 - x : x - 15) / 9.0f;
          float dy = (y < 16 ? 16 - y : y - 15) / 12.0f;
          float d = (dx + dy) * 0.5f;
          r = 255; g = 222 - (int)(52 * d); b = 140 - (int)(70 * d); a = 255;
          if (n < 0.08f) { g += 6; }
        }
      } else if (kind == 6) {
        /* hanging lantern: the cage drawn small and centred with clear
         * margins. mesh_lamp samples only the middle window (u .30-.70,
         * v .28-.72) for the body and draws the chain from the iron plate,
         * so the margins stay empty and the icon reads as the hanging one. */
        if (x >= 10 && x <= 22 && y >= 9 && y <= 23) {
          int frame = (x == 10 || x == 22 || y == 9 || y == 23);
          int bar = (x == 13 || x == 14 || x == 18 || x == 19);
          int ring = (y == 12 || y == 20);
          if (frame || bar || ring) {
            r = 62; g = 50; b = 40; a = 255;
            if (n < 0.1f) { r += 10; g += 9; b += 7; }
          } else {
            float dx = (x < 16 ? 16 - x : x - 15) / 4.0f;
            float dy = (y < 16 ? 16 - y : y - 15) / 5.0f;
            float d = (dx + dy) * 0.5f;
            r = 255; g = 214 - (int)(58 * d); b = 128 - (int)(76 * d); a = 255;
            if (n < 0.08f) { g += 8; b += 10; }
          }
        }
      } else if (kind == 4) {
        paint_carpet(t, 172, 62, 52);
      } else if (kind == 5) {
        /* painting: gilded frame over a tiny landscape */
        if (x <= 1 || x >= 30 || y <= 1 || y >= 30) { r = 96; g = 66; b = 38; a = 255; }
        else if (y < 18) {
          r = 128; g = 178; b = 224; a = 255;
          if (x >= 20 && x <= 25 && y >= 4 && y <= 9) { r = 250; g = 226; b = 120; }
        } else {
          r = 96; g = 148; b = 74; a = 255;
          if (n < 0.12f) { r -= 18; g -= 14; b -= 12; }
          if (y < 22) { r = 116; g = 166; b = 88; }
        }
      } else {
        /* bookshelf: plank shelves packed with books */
        r = 150; g = 120; b = 76; a = 255;
        if (n < 0.12f) { r -= 16; g -= 14; b -= 10; }
        if (y <= 2 || y >= 29) { r = 120; g = 94; b = 58; }
        else if ((y >= 4 && y <= 13) || (y >= 18 && y <= 27)) {
          r = 58; g = 44; b = 30;
          int col = ((x / 3) * 7 + (y / 5) * 13) % 5;
          int bc[5][3] = {{168,60,52},{70,96,158},{86,124,66},{150,110,60},{120,70,120}};
          r = bc[col][0]; g = bc[col][1]; b = bc[col][2];
          if (n < 0.14f) { r -= 24; g -= 20; b -= 18; }
          if (x % 3 == 0) { r -= 30; g -= 26; b -= 22; }
        }
      }
      tpx(t, x, y, r, g, b, a);
    }
}

static void paint_water(T t) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      float w = sinf((float)x * 0.42f + (float)y * 0.17f) * 10.0f;
      float w2 = sinf((float)y * 0.63f) * 7.0f;
      int n = jitter(x, y, t.tile, 6);
      tpx(t, x, y, 54 + n + (int)w, 124 + n + (int)w, 198 + n + (int)(w + w2), 168);
    }
}

static void paint_sky(T t, int zr, int zg, int zb, int hr, int hg, int hb) {
  /* Smooth ramp only: the sky is drawn with linear filtering, and a baked bayer dither
     would magnify into visible 8px checks across the screen. */
  for (int y = 0; y < ATLAS_TILE; ++y) {
    float k = (float)y / (float)(ATLAS_TILE - 1);
    k = k * k * (3.0f - 2.0f * k) * 0.35f + k * 0.65f;
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int d = 0;
      tpx(t, x, y, (int)fox_lerp((float)zr, (float)hr, k) + d,
          (int)fox_lerp((float)zg, (float)hg, k) + d, (int)fox_lerp((float)zb, (float)hb, k) + d, 255);
    }
  }
}

static void paint_stars(T t) {
  tfill(t, 0, 0, 0, 0);
  FoxRng rng;
  rng_seed(&rng, 0x5eedf09aull);
  for (int i = 0; i < 70; ++i) {
    int x = rng_below(&rng, ATLAS_TILE), y = rng_below(&rng, ATLAS_TILE);
    int b = 150 + rng_below(&rng, 105);
    int a = 90 + rng_below(&rng, 165);
    tpx(t, x, y, b, b, b + 12, a);
    if (b > 235) tpx(t, x + 1, y, b - 60, b - 60, b - 40, 70);
  }
}

static void disc(T t, float cx, float cy, float rad, int r, int g, int b, float soft) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      float dx = (float)x - cx, dy = (float)y - cy;
      float d = sqrtf(dx * dx + dy * dy);
      float a = 1.0f - (d - (rad - soft)) / soft;
      a = fox_clampf(a, 0.0f, 1.0f);
      if (a > 0.0f) tpx(t, x, y, r, g, b, (int)(a * 255.0f));
    }
}

static void paint_eye(T t) {
  /* Sclera, soft rim, wide dark iris and one catchlight. The iris fills most
     of the tile so the bead reads as an eye from every angle, and the glint
     offset up-left gives it a wet shine instead of a flat dot. */
  tgrain(t, 238, 236, 232, 4);
  disc(t, 16.0f, 16.0f, 8.6f, 74, 58, 52, 1.5f);
  disc(t, 16.0f, 16.0f, 7.0f, 34, 28, 26, 2.0f);
  disc(t, 13.6f, 13.2f, 2.1f, 250, 250, 248, 1.2f);
}

/* Tiger coats: a fur base crossed by wavy vertical stripes. The white variant
 * reuses the same painter with a pale base and grey stripes. */
static void paint_stripes(T t, int r, int g, int b, int sr, int sg, int sb) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int strand = (((x + (y / 4) * 2) * 5 + y) % 7 == 0) ? -14 : 0;
      int n = jitter(x, y, t.tile, 9);
      float wave = sinf(y * 0.55f + (float)x * 0.28f) * 1.6f;
      int sx = x + (int)wave;
      if ((sx % 9) < 3)
        tpx(t, x, y, sr + n / 2, sg + n / 2, sb + n / 2, 255);
      else
        tpx(t, x, y, r + n + strand, g + n + strand, b + n + strand, 255);
    }
}

static void paint_sun(T t) {
  tfill(t, 0, 0, 0, 0);
  disc(t, 15.5f, 15.5f, 14.0f, 255, 240, 190, 8.0f);
  disc(t, 15.5f, 15.5f, 9.5f, 255, 252, 235, 4.0f);
}

static void paint_moon(T t) {
  tfill(t, 0, 0, 0, 0);
  disc(t, 15.5f, 15.5f, 12.0f, 236, 238, 246, 4.0f);
  FoxRng rng;
  rng_seed(&rng, 77u);
  for (int i = 0; i < 7; ++i) {
    float a = rng_float(&rng) * 6.2832f, rr = rng_float(&rng) * 6.5f;
    float cr = 1.2f + rng_float(&rng) * 1.8f;
    int cx = (int)(15.5f + cosf(a) * rr), cy = (int)(15.5f + sinf(a) * rr);
    for (int y = -3; y <= 3; ++y)
      for (int x = -3; x <= 3; ++x) {
        if ((float)(x * x + y * y) > cr * cr) continue;
        uint8_t *base = t.img + ((size_t)((t.tile / ATLAS_GRID) * ATLAS_TILE + cy + y) * ATLAS_PX +
                                 ((t.tile % ATLAS_GRID) * ATLAS_TILE + cx + x)) * 4;
        if (base[3] > 200) { base[0] = 205; base[1] = 208; base[2] = 218; }
      }
  }
}

static void paint_fur(T t, int r, int g, int b, int len) {
  for (int y = 0; y < ATLAS_TILE; ++y)
    for (int x = 0; x < ATLAS_TILE; ++x) {
      int strand = (((x + (y / 4) * 2) * 5 + y) % len == 0) ? -16 : 0;
      int n = jitter(x, y, t.tile, 9);
      tpx(t, x, y, r + n + strand, g + n + strand, b + n + strand, 255);
    }
  speckles(t, 10, r + 16, g + 16, b + 16, 2, 53);
}

/* --------------------------------------------------------------- building */

void atlas_build(GLuint *out_atlas, GLuint *out_font) {
  static uint8_t img[ATLAS_PX * ATLAS_PX * 4];
  memset(img, 255, sizeof(img));

  T t;
  t.img = img;

  /* primary */
  t.tile = TL_RED; paint_color(t, 206, 44, 46);
  t.tile = TL_YELLOW; paint_color(t, 236, 196, 40);
  t.tile = TL_BLUE; paint_color(t, 48, 86, 196);
  /* secondary */
  t.tile = TL_ORANGE; paint_color(t, 230, 124, 36);
  t.tile = TL_GREEN; paint_color(t, 58, 158, 64);
  t.tile = TL_VIOLET; paint_color(t, 136, 66, 178);
  /* tertiary */
  t.tile = TL_RED_ORANGE; paint_color(t, 226, 78, 38);
  t.tile = TL_YELLOW_ORANGE; paint_color(t, 240, 162, 34);
  t.tile = TL_YELLOW_GREEN; paint_color(t, 150, 190, 48);
  t.tile = TL_BLUE_GREEN; paint_color(t, 32, 150, 138);
  t.tile = TL_BLUE_VIOLET; paint_color(t, 82, 64, 182);
  t.tile = TL_RED_VIOLET; paint_color(t, 184, 54, 128);
  t.tile = TL_GRASS_TOP; paint_grass_top(t);
  t.tile = TL_GRASS_SIDE; paint_grass_side(t);
  t.tile = TL_DIRT; paint_dirt(t);
  t.tile = TL_LOG_SIDE; paint_log_side(t);
  t.tile = TL_LOG_TOP; paint_log_top(t);
  t.tile = TL_PLANK; paint_plank(t);
  {
    int rim[3], core[3];
    t.tile = TL_BIRCH_SIDE; paint_log_side_c(t, 216, 212, 200);
    rim[0] = 196; rim[1] = 192; rim[2] = 182; core[0] = 206; core[1] = 186; core[2] = 148;
    t.tile = TL_BIRCH_TOP; paint_log_top_c(t, rim, core);
    t.tile = TL_BIRCH_PLANK; paint_plank_c(t, 218, 202, 162);
    t.tile = TL_SPRUCE_SIDE; paint_log_side_c(t, 70, 48, 30);
    rim[0] = 64; rim[1] = 44; rim[2] = 26; core[0] = 128; core[1] = 96; core[2] = 58;
    t.tile = TL_SPRUCE_TOP; paint_log_top_c(t, rim, core);
    t.tile = TL_SPRUCE_PLANK; paint_plank_c(t, 138, 102, 62);
    t.tile = TL_JUNGLE_SIDE; paint_log_side_c(t, 118, 82, 50);
    rim[0] = 110; rim[1] = 76; rim[2] = 44; core[0] = 168; core[1] = 124; core[2] = 80;
    t.tile = TL_JUNGLE_TOP; paint_log_top_c(t, rim, core);
    t.tile = TL_JUNGLE_PLANK; paint_plank_c(t, 162, 118, 78);
    t.tile = TL_ACACIA_SIDE; paint_log_side_c(t, 146, 138, 126);
    rim[0] = 138; rim[1] = 130; rim[2] = 118; core[0] = 178; core[1] = 140; core[2] = 96;
    t.tile = TL_ACACIA_TOP; paint_log_top_c(t, rim, core);
    t.tile = TL_ACACIA_PLANK; paint_plank_c(t, 198, 118, 58);
    t.tile = TL_DARK_SIDE; paint_log_side_c(t, 56, 40, 26);
    rim[0] = 50; rim[1] = 36; rim[2] = 22; core[0] = 100; core[1] = 70; core[2] = 42;
    t.tile = TL_DARK_TOP; paint_log_top_c(t, rim, core);
    t.tile = TL_DARK_PLANK; paint_plank_c(t, 92, 64, 38);
  }
  t.tile = TL_LEAVES; paint_leaves(t);
  t.tile = TL_STONE; paint_stone(t);
  t.tile = TL_COBBLE; paint_cobble(t);
  t.tile = TL_SLATE; paint_slate(t);
  t.tile = TL_SAND; paint_sand(t);
  t.tile = TL_V_GRASS; paint_veg(t, 0);
  t.tile = TL_V_TALL_GRASS; paint_veg(t, 1);
  t.tile = TL_V_FERN; paint_veg(t, 2);
  t.tile = TL_V_BUSH; paint_veg(t, 3);
  t.tile = TL_V_FLOWER_RED; paint_veg(t, 4);
  t.tile = TL_V_FLOWER_YELLOW; paint_veg(t, 5);
  t.tile = TL_V_TALL_FLOWER; paint_veg(t, 6);
  t.tile = TL_V_MUSHROOM_RED; paint_veg(t, 7);
  t.tile = TL_V_MUSHROOM_BROWN; paint_veg(t, 8);
  t.tile = TL_V_SAPLING; paint_veg(t, 9);
  t.tile = TL_V_VINE; paint_veg(t, 10);
  t.tile = TL_V_POT; paint_veg(t, 11);
  t.tile = TL_SANDSTONE; paint_mats(t, 0);
  t.tile = TL_RED_SANDSTONE; paint_mats(t, 1);
  t.tile = TL_TERRACOTTA; paint_mats(t, 2);
  t.tile = TL_MARBLE; paint_mats(t, 3);
  t.tile = TL_POLISHED_STONE; paint_mats(t, 4);
  t.tile = TL_MOSSY_STONE; paint_mats(t, 5);
  t.tile = TL_MOSSY_BRICKS; paint_mats(t, 6);
  t.tile = TL_CRACKED_BRICKS; paint_mats(t, 7);
  t.tile = TL_SNOW; paint_mats(t, 8);
  t.tile = TL_CLAY; paint_mats(t, 9);
  t.tile = TL_TORCH; paint_deco(t, 0);
  t.tile = TL_CANDLE; paint_deco(t, 1);
  t.tile = TL_LANTERN; paint_deco(t, 2);
  t.tile = TL_HANGING_LANTERN; paint_deco(t, 6);
  t.tile = TL_STREET_LAMP; paint_deco(t, 3);
  t.tile = TL_CARPET; paint_deco(t, 4);
  t.tile = TL_IRON; paint_iron(t);
  t.tile = TL_CARPET_WHITE; paint_carpet(t, 238, 238, 240);
  t.tile = TL_CARPET_BLACK; paint_carpet(t, 30, 30, 34);
  t.tile = TL_CARPET_LGRAY; paint_carpet(t, 152, 152, 156);
  t.tile = TL_CARPET_DGRAY; paint_carpet(t, 80, 80, 84);
  t.tile = TL_CARPET_YELLOW; paint_carpet(t, 236, 196, 40);
  t.tile = TL_CARPET_BLUE; paint_carpet(t, 48, 86, 196);
  t.tile = TL_CARPET_ORANGE; paint_carpet(t, 230, 124, 36);
  t.tile = TL_CARPET_GREEN; paint_carpet(t, 58, 158, 64);
  t.tile = TL_CARPET_VIOLET; paint_carpet(t, 136, 66, 178);
  t.tile = TL_CARPET_RED_ORANGE; paint_carpet(t, 226, 78, 38);
  t.tile = TL_CARPET_YELLOW_ORANGE; paint_carpet(t, 240, 162, 34);
  t.tile = TL_CARPET_YELLOW_GREEN; paint_carpet(t, 150, 190, 48);
  t.tile = TL_CARPET_BLUE_GREEN; paint_carpet(t, 32, 150, 138);
  t.tile = TL_CARPET_BLUE_VIOLET; paint_carpet(t, 82, 64, 182);
  t.tile = TL_CARPET_RED_VIOLET; paint_carpet(t, 184, 54, 128);
  t.tile = TL_PAINTING; paint_deco(t, 5);
  t.tile = TL_BOOKSHELF; paint_deco(t, 6);
  /* biome flora, frozen water and the three new leaf types */
  t.tile = TL_CACTUS; paint_cactus(t);
  t.tile = TL_ICE; paint_ice(t);
  t.tile = TL_BAMBOO; paint_bamboo(t);
  t.tile = TL_LEAVES_SPRUCE; paint_leaves_c(t, 34, 84, 44);
  t.tile = TL_LEAVES_JUNGLE; paint_leaves_c(t, 74, 166, 58);
  t.tile = TL_LEAVES_ACACIA; paint_leaves_c(t, 106, 138, 52);
  t.tile = TL_STONE_BRICK; paint_arch(t, 0);
  t.tile = TL_DOOR_BOT; paint_arch(t, 1);
  t.tile = TL_DOOR_TOP; paint_arch(t, 2);
  t.tile = TL_GATE; paint_arch(t, 3);
  t.tile = TL_LEAVES_BIRCH; paint_leaves_c(t, 122, 168, 84);
  t.tile = TL_WATER; paint_water(t);
  {
    struct { int tile; int r, g, b, a; } gl[15] = {
        {TL_GLASS, 198, 218, 228, 40},
        {TL_GLASS_WHITE, 236, 238, 240, 150},
        {TL_GLASS_BLACK, 34, 34, 40, 170},
        {TL_GLASS_RED, 206, 44, 46, 150},
        {TL_GLASS_YELLOW, 236, 196, 40, 150},
        {TL_GLASS_BLUE, 48, 86, 196, 150},
        {TL_GLASS_ORANGE, 230, 124, 36, 150},
        {TL_GLASS_GREEN, 58, 158, 64, 150},
        {TL_GLASS_VIOLET, 136, 66, 178, 150},
        {TL_GLASS_RED_ORANGE, 226, 78, 38, 150},
        {TL_GLASS_YELLOW_ORANGE, 240, 162, 34, 150},
        {TL_GLASS_YELLOW_GREEN, 150, 190, 48, 150},
        {TL_GLASS_BLUE_GREEN, 32, 150, 138, 150},
        {TL_GLASS_BLUE_VIOLET, 82, 64, 182, 150},
        {TL_GLASS_RED_VIOLET, 184, 54, 128, 150},
    };
    for (unsigned i = 0; i < sizeof(gl) / sizeof(gl[0]); ++i) {
      t.tile = gl[i].tile;
      paint_glass_c(t, gl[i].r, gl[i].g, gl[i].b, gl[i].a);
    }
  }
  t.tile = TL_WHITE; tfill(t, 255, 255, 255, 255);
  t.tile = TL_BLK_WHITE; paint_color(t, 238, 238, 240);
  t.tile = TL_BLK_BLACK; paint_color(t, 30, 30, 34);
  t.tile = TL_BLK_LGRAY; paint_color(t, 152, 152, 156);
  t.tile = TL_BLK_DGRAY; paint_color(t, 80, 80, 84);
  t.tile = TL_CONC_WHITE; paint_concrete(t, 226, 226, 228);
  t.tile = TL_CONC_BLACK; paint_concrete(t, 42, 42, 46);
  t.tile = TL_CONC_LGRAY; paint_concrete(t, 168, 168, 172);
  t.tile = TL_CONC_DGRAY; paint_concrete(t, 92, 92, 96);
  t.tile = TL_FUR_ORANGE; paint_fur(t, 214, 118, 46, 7);
  t.tile = TL_FUR_CREAM; paint_fur(t, 240, 228, 206, 9);
  t.tile = TL_FUR_DARK; paint_fur(t, 62, 48, 44, 6);
  t.tile = TL_FUR_BLACK; tgrain(t, 26, 24, 24, 6);
  t.tile = TL_RABBIT_TAN; paint_fur(t, 196, 168, 132, 9);
  t.tile = TL_RABBIT_CREAM; paint_fur(t, 236, 226, 210, 11);
  t.tile = TL_CHICK_WHITE; paint_fur(t, 240, 238, 232, 5);
  t.tile = TL_CHICK_COMB; tgrain(t, 214, 64, 58, 8);
  t.tile = TL_CHICK_BEAK; tgrain(t, 238, 180, 60, 7);
  t.tile = TL_DEER_BROWN; paint_fur(t, 156, 108, 68, 8);
  t.tile = TL_DEER_CREAM; paint_fur(t, 226, 206, 178, 10);
  t.tile = TL_DEER_HOOF; tgrain(t, 62, 52, 46, 6);
  t.tile = TL_TAIL_TIP; paint_fur(t, 242, 238, 232, 9);
  t.tile = TL_SKY_DAY; paint_sky(t, 74, 138, 226, 198, 224, 244);
  t.tile = TL_SKY_NIGHT; paint_sky(t, 8, 12, 34, 42, 52, 92);
  t.tile = TL_STARS; paint_stars(t);
  t.tile = TL_SUN; paint_sun(t);
  t.tile = TL_MOON; paint_moon(t);
  t.tile = TL_PAW; tgrain(t, 58, 46, 42, 6);
  t.tile = TL_EAR_INNER; tgrain(t, 128, 78, 84, 7);
  t.tile = TL_EYE; paint_eye(t);
  t.tile = TL_BOAR_BROWN; paint_fur(t, 96, 66, 44, 7);
  t.tile = TL_WOLF_GRAY; paint_fur(t, 118, 118, 124, 7);
  t.tile = TL_TIGER_COAT; paint_stripes(t, 216, 120, 40, 36, 30, 28);
  t.tile = TL_WTIGER_COAT; paint_stripes(t, 238, 236, 230, 74, 72, 78);
  t.tile = TL_WOLF_CREAM; paint_fur(t, 214, 210, 200, 8);
  t.tile = TL_DUCK_BROWN; paint_fur(t, 148, 106, 60, 8);
  t.tile = TL_DUCK_GREEN; paint_fur(t, 52, 108, 62, 7);
  t.tile = TL_EAGLE_BROWN; paint_fur(t, 74, 56, 40, 6);
  t.tile = TL_FISH_BLUE; tgrain(t, 74, 116, 168, 9);
  t.tile = TL_TURTLE_SHELL; tgrain(t, 78, 122, 66, 8);
  t.tile = TL_AXO_PINK; paint_fur(t, 236, 158, 168, 7);


  glGenTextures(1, out_atlas);
  glBindTexture(GL_TEXTURE_2D, *out_atlas);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ATLAS_PX, ATLAS_PX, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  atlas_font_upload(out_font);
}

void atlas_tile_uv(int tile, float *u0, float *v0, float *u1, float *v1) {
  float s = 1.0f / (float)ATLAS_GRID;
  float half = 0.5f / (float)ATLAS_PX;
  *u0 = (float)(tile % ATLAS_GRID) * s + half;
  *v0 = (float)(tile / ATLAS_GRID) * s + half;
  *u1 = *u0 + s - 2.0f * half;
  *v1 = *v0 + s - 2.0f * half;
}

void atlas_sub_uv(int tile, int tx, int ty, int tw, int th, float *u, float *v) {
  float s = 1.0f / (float)ATLAS_PX;
  *u = ((float)(tile % ATLAS_GRID) * ATLAS_TILE + (float)tx + 0.5f) * s;
  *v = ((float)(tile / ATLAS_GRID) * ATLAS_TILE + (float)ty + 0.5f) * s;
  (void)tw;
  (void)th;
}
