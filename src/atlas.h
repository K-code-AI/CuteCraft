/* Foxcraft - the single procedural texture atlas.
 *
 * Everything the game draws lives in two textures built once at boot:
 *   atlas  256x256  - 8x8 grid of 32px tiles: block faces, pelts, sky, swatches
 *   font   128x64  - 6x8 cells for ASCII 32..127
 * No asset files, no loading, nothing uploaded per frame.
 */
#ifndef FOX_ATLAS_H
#define FOX_ATLAS_H

#include <GLES2/gl2.h>
#include <stdint.h>

#define ATLAS_PX 256
#define ATLAS_TILE 32
#define ATLAS_GRID 8 /* ATLAS_PX / ATLAS_TILE */

typedef enum {
  TL_COLOR_A = 0,   /* basic colour: fox orange     */
  TL_COLOR_B,       /* secondary colour: teal        */
  TL_COLOR_C,       /* tertiary colour: violet       */
  TL_GRASS_TOP,
  TL_GRASS_SIDE,
  TL_DIRT,
  TL_LOG_SIDE,
  TL_LOG_TOP,
  TL_PLANK,
  TL_LEAVES,
  TL_STONE,
  TL_COBBLE,
  TL_SLATE,
  TL_SAND,
  TL_WATER,
  TL_WHITE, /* row 1 */
  TL_FUR_ORANGE,
  TL_FUR_CREAM,
  TL_FUR_DARK,
  TL_FUR_BLACK,
  TL_RABBIT_TAN,
  TL_RABBIT_CREAM,
  TL_CHICK_WHITE,
  TL_CHICK_COMB, /* row 2 */
  TL_CHICK_BEAK,
  TL_DEER_BROWN,
  TL_DEER_CREAM,
  TL_DEER_HOOF,
  TL_TAIL_TIP,
  TL_STONE_SMOOTH,
  TL_MOSS,
  TL_LEAF_DARK, /* row 3 */
  TL_SKY_DAY,
  TL_SKY_NIGHT,
  TL_STARS,
  TL_SUN,
  TL_MOON,
  TL_GRIT,
  TL_PAW,
  TL_EAR_INNER, /* row 4 */
  TL_FREE_0,
  TL_FREE_1,
  TL_FREE_2,
  TL_FREE_3,
  TL_FREE_4,
  TL_FREE_5,
  TL_FREE_6,
  TL_TILE_COUNT
} AtlasTile;

/* Uploads both textures; *out_atlas and *out_font receive the GL names. */
void atlas_build(GLuint *out_atlas, GLuint *out_font);

/* Tile rectangle in normalised atlas coordinates (0..1). */
void atlas_tile_uv(int tile, float *u0, float *v0, float *u1, float *v1);

/* UV for a sub-rectangle of a tile in texel units - used by particles. */
void atlas_sub_uv(int tile, int tx, int ty, int tw, int th, float *u, float *v);

#endif /* FOX_ATLAS_H */
