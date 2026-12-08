/* CuteCraft - the single procedural texture atlas.
 *
 * Everything the game draws lives in two textures built once at boot:
 *   atlas  512x512  - 16x16 grid of 32px tiles: block faces, pelts, sky, swatches
 *   font   128x64  - 6x8 cells for ASCII 32..127
 * No asset files, no loading, nothing uploaded per frame.
 */
#ifndef FOX_ATLAS_H
#define FOX_ATLAS_H

#include <GLES2/gl2.h>
#include <stdint.h>

#define ATLAS_PX 512
#define ATLAS_TILE 32
#define ATLAS_GRID (ATLAS_PX / ATLAS_TILE)

typedef enum {
  /* The artist's colour wheel, all twelve of it: three primaries, three
   * secondaries and the six tertiaries between them. Blocks use these as
   * paint - the fox's own fur colours further down are a separate set. */
  TL_RED = 0,
  TL_YELLOW,
  TL_BLUE,
  TL_ORANGE,
  TL_GREEN,
  TL_VIOLET,
  TL_RED_ORANGE,
  TL_YELLOW_ORANGE,
  TL_YELLOW_GREEN,
  TL_BLUE_GREEN,
  TL_BLUE_VIOLET,
  TL_RED_VIOLET,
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
  TL_SKY_DAY,
  TL_SKY_NIGHT,
  TL_STARS,
  TL_SUN,
  TL_MOON,
  TL_PAW,
  TL_EAR_INNER,
  TL_EYE, /* white with one black pupil: what the rigs' eyes are painted with */
  TL_BOAR_BROWN,
  TL_WOLF_GRAY,
  TL_WOLF_CREAM,
  TL_DUCK_BROWN,
  TL_DUCK_GREEN,
  TL_EAGLE_BROWN,
  TL_FISH_BLUE,
  TL_TURTLE_SHELL,
  TL_AXO_PINK,
  TL_TIGER_COAT,
  TL_WTIGER_COAT,
  /* the grey family and its concrete, phase 5 */
  TL_BLK_WHITE,
  TL_BLK_BLACK,
  TL_BLK_LGRAY,
  TL_BLK_DGRAY,
  TL_CONC_WHITE,
  TL_CONC_BLACK,
  TL_CONC_LGRAY,
  TL_CONC_DGRAY,
  /* the six wood types: side, end-grain and planks (oak keeps the originals) */
  TL_BIRCH_SIDE,
  TL_BIRCH_TOP,
  TL_BIRCH_PLANK,
  TL_SPRUCE_SIDE,
  TL_SPRUCE_TOP,
  TL_SPRUCE_PLANK,
  TL_JUNGLE_SIDE,
  TL_JUNGLE_TOP,
  TL_JUNGLE_PLANK,
  TL_ACACIA_SIDE,
  TL_ACACIA_TOP,
  TL_ACACIA_PLANK,
  TL_DARK_SIDE,
  TL_DARK_TOP,
  TL_DARK_PLANK,
  /* Glass: one tile per stain, shared by the block and its pane. */
  TL_GLASS,
  TL_GLASS_WHITE,
  TL_GLASS_BLACK,
  TL_GLASS_RED,
  TL_GLASS_YELLOW,
  TL_GLASS_BLUE,
  TL_GLASS_ORANGE,
  TL_GLASS_GREEN,
  TL_GLASS_VIOLET,
  TL_GLASS_RED_ORANGE,
  TL_GLASS_YELLOW_ORANGE,
  TL_GLASS_YELLOW_GREEN,
  TL_GLASS_BLUE_GREEN,
  TL_GLASS_BLUE_VIOLET,
  TL_GLASS_RED_VIOLET,
  /* Vegetation: drawn on transparency, alpha-tested like leaves. */
  TL_V_GRASS,
  TL_V_TALL_GRASS,
  TL_V_FERN,
  TL_V_BUSH,
  TL_V_FLOWER_RED,
  TL_V_FLOWER_YELLOW,
  TL_V_TALL_FLOWER,
  TL_V_MUSHROOM_RED,
  TL_V_MUSHROOM_BROWN,
  TL_V_SAPLING,
  TL_V_VINE,
  TL_V_POT,
  TL_LEAVES_BIRCH,
  TL_SANDSTONE,
  TL_RED_SANDSTONE,
  TL_TERRACOTTA,
  TL_MARBLE,
  TL_POLISHED_STONE,
  TL_MOSSY_STONE,
  TL_MOSSY_BRICKS,
  TL_CRACKED_BRICKS,
  TL_SNOW,
  TL_CLAY,
  TL_STONE_BRICK,
  TL_DOOR_BOT,
  TL_DOOR_TOP,
  TL_GATE,
  TL_TORCH,
  TL_CANDLE,
  TL_LANTERN,
  /* Hanging lantern: same cage but drawn small and centred with clear
   * margins, so its icon and world body read as the hanging variant. */
  TL_HANGING_LANTERN,
  TL_STREET_LAMP,
  TL_CARPET,
  /* Iron plate: the fitted metal under the lamp bodies, poles, chains and
   * caps, so a sprite tile is never stretched over a metal part. */
  TL_IRON,
  /* One weave tile per colour the dyes come in, same pattern as TL_CARPET. */
  TL_CARPET_WHITE,
  TL_CARPET_BLACK,
  TL_CARPET_LGRAY,
  TL_CARPET_DGRAY,
  TL_CARPET_YELLOW,
  TL_CARPET_BLUE,
  TL_CARPET_ORANGE,
  TL_CARPET_GREEN,
  TL_CARPET_VIOLET,
  TL_CARPET_RED_ORANGE,
  TL_CARPET_YELLOW_ORANGE,
  TL_CARPET_YELLOW_GREEN,
  TL_CARPET_BLUE_GREEN,
  TL_CARPET_BLUE_VIOLET,
  TL_CARPET_RED_VIOLET,
  TL_PAINTING,
  TL_BOOKSHELF,
  /* Biome flora and frozen water, and the leaf types the tree species carry. */
  TL_CACTUS,
  TL_ICE,
  TL_BAMBOO,
  TL_LEAVES_SPRUCE,
  TL_LEAVES_JUNGLE,
  TL_LEAVES_ACACIA,
  TL_TILE_COUNT
} AtlasTile;

/* Uploads both textures; *out_atlas and *out_font receive the GL names. */
void atlas_build(GLuint *out_atlas, GLuint *out_font);

/* Tile rectangle in normalised atlas coordinates (0..1). */
void atlas_tile_uv(int tile, float *u0, float *v0, float *u1, float *v1);

/* UV for a sub-rectangle of a tile in texel units - used by particles. */
void atlas_sub_uv(int tile, int tx, int ty, int tw, int th, float *u, float *v);

#endif /* FOX_ATLAS_H */
