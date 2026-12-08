/* CuteCraft - the voxel world: storage, generation, and the change log.
 *
 * Worlds are a fixed box chosen at creation (see WorldSpec in cfg.h), split
 * into CHUNK_XZ wide columns that stream in and out. Nothing about the size is
 * baked in - the same code drives the 96^2 and the 192^2 presets.
 */
#ifndef FOX_WORLD_H
#define FOX_WORLD_H

#include "cfg.h"
#include "mat.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  BLK_AIR = 0,
  /* The twelve colours of the wheel: primary, secondary, then tertiary. */
  BLK_RED,
  BLK_YELLOW,
  BLK_BLUE,
  BLK_ORANGE,
  BLK_GREEN,
  BLK_VIOLET,
  BLK_RED_ORANGE,
  BLK_YELLOW_ORANGE,
  BLK_YELLOW_GREEN,
  BLK_BLUE_GREEN,
  BLK_BLUE_VIOLET,
  BLK_RED_VIOLET,
  BLK_GRASS,
  BLK_DIRT,
  BLK_LOG,
  BLK_PLANK,
  BLK_LEAVES,
  BLK_STONE,
  BLK_COBBLE,
  BLK_SLATE,
  BLK_SAND,
  BLK_WATER,
  BLK_WHITE,
  BLK_BLACK,
  BLK_LGRAY,
  BLK_DGRAY,
  BLK_CONC_WHITE,
  BLK_CONC_BLACK,
  BLK_CONC_LGRAY,
  BLK_CONC_DGRAY,
  BLK_BIRCH_LOG,
  BLK_BIRCH_PLANK,
  BLK_BIRCH_SLAB,
  BLK_BIRCH_STAIR,
  BLK_BIRCH_FENCE,
  BLK_SPRUCE_LOG,
  BLK_SPRUCE_PLANK,
  BLK_SPRUCE_SLAB,
  BLK_SPRUCE_STAIR,
  BLK_SPRUCE_FENCE,
  BLK_JUNGLE_LOG,
  BLK_JUNGLE_PLANK,
  BLK_JUNGLE_SLAB,
  BLK_JUNGLE_STAIR,
  BLK_JUNGLE_FENCE,
  BLK_ACACIA_LOG,
  BLK_ACACIA_PLANK,
  BLK_ACACIA_SLAB,
  BLK_ACACIA_STAIR,
  BLK_ACACIA_FENCE,
  BLK_DARK_LOG,
  BLK_DARK_PLANK,
  BLK_DARK_SLAB,
  BLK_DARK_STAIR,
  BLK_DARK_FENCE,
  BLK_OAK_SLAB,
  BLK_OAK_STAIR,
  BLK_OAK_FENCE,
  BLK_GLASS,
  BLK_GLASS_PANE,
  BLK_GLASS_WHITE,
  BLK_GLASS_WHITE_PANE,
  BLK_GLASS_BLACK,
  BLK_GLASS_BLACK_PANE,
  BLK_GLASS_RED,
  BLK_GLASS_RED_PANE,
  BLK_GLASS_YELLOW,
  BLK_GLASS_YELLOW_PANE,
  BLK_GLASS_BLUE,
  BLK_GLASS_BLUE_PANE,
  BLK_GLASS_ORANGE,
  BLK_GLASS_ORANGE_PANE,
  BLK_GLASS_GREEN,
  BLK_GLASS_GREEN_PANE,
  BLK_GLASS_VIOLET,
  BLK_GLASS_VIOLET_PANE,
  BLK_GLASS_RED_ORANGE,
  BLK_GLASS_RED_ORANGE_PANE,
  BLK_GLASS_YELLOW_ORANGE,
  BLK_GLASS_YELLOW_ORANGE_PANE,
  BLK_GLASS_YELLOW_GREEN,
  BLK_GLASS_YELLOW_GREEN_PANE,
  BLK_GLASS_BLUE_GREEN,
  BLK_GLASS_BLUE_GREEN_PANE,
  BLK_GLASS_BLUE_VIOLET,
  BLK_GLASS_BLUE_VIOLET_PANE,
  BLK_GLASS_RED_VIOLET,
  BLK_GLASS_RED_VIOLET_PANE,
  /* Vegetation: alpha-tested sprites, never solid, some only placeable
   * against a surface (place_on). */
  BLK_SHORT_GRASS,
  BLK_TALL_GRASS,
  BLK_FERN,
  BLK_BUSH,
  BLK_FLOWER_RED,
  BLK_FLOWER_YELLOW,
  BLK_TALL_FLOWER,
  BLK_MUSHROOM_RED,
  BLK_MUSHROOM_BROWN,
  BLK_SAPLING,
  BLK_VINE,
  BLK_OAK_LEAVES,
  BLK_BIRCH_LEAVES,
  BLK_FLOWER_POT,
  BLK_SANDSTONE,
  BLK_RED_SANDSTONE,
  BLK_TERRACOTTA,
  BLK_MARBLE,
  BLK_POLISHED_STONE,
  BLK_MOSSY_STONE,
  BLK_MOSSY_BRICKS,
  BLK_CRACKED_BRICKS,
  BLK_SNOW,
  BLK_CLAY,
  BLK_STONE_STAIRS,
  BLK_STONE_SLAB,
  BLK_STONE_WALL,
  BLK_PILLAR,
  BLK_COLUMN,
  BLK_GATE,
  BLK_GATE_OPEN,
  BLK_DOOR,
  BLK_DOOR_OPEN,
  BLK_TORCH,
  BLK_CANDLE,
  BLK_LANTERN,
  BLK_HANGING_LANTERN,
  BLK_STREET_LAMP,
  BLK_CARPET,
  BLK_PAINTING,
  BLK_BOOKSHELF,
  /* Oriented stair variants. Placement picks the variant whose open side
   * faces the player, so a stair keeps the orientation it was placed with
   * instead of re-deriving it from whatever neighbour appears later. The
   * base ids above stay the +X orientation for old saves. Appended after
   * everything else so every saved block id keeps its meaning. */
  BLK_BIRCH_STAIR_XM,
  BLK_BIRCH_STAIR_ZP,
  BLK_BIRCH_STAIR_ZM,
  BLK_SPRUCE_STAIR_XM,
  BLK_SPRUCE_STAIR_ZP,
  BLK_SPRUCE_STAIR_ZM,
  BLK_JUNGLE_STAIR_XM,
  BLK_JUNGLE_STAIR_ZP,
  BLK_JUNGLE_STAIR_ZM,
  BLK_ACACIA_STAIR_XM,
  BLK_ACACIA_STAIR_ZP,
  BLK_ACACIA_STAIR_ZM,
  BLK_DARK_STAIR_XM,
  BLK_DARK_STAIR_ZP,
  BLK_DARK_STAIR_ZM,
  BLK_OAK_STAIR_XM,
  BLK_OAK_STAIR_ZP,
  BLK_OAK_STAIR_ZM,
  BLK_STONE_STAIRS_XM,
  BLK_STONE_STAIRS_ZP,
  BLK_STONE_STAIRS_ZM,
  /* One carpet per colour the dyes come in, the original red included. */
  BLK_CARPET_WHITE,
  BLK_CARPET_BLACK,
  BLK_CARPET_LGRAY,
  BLK_CARPET_DGRAY,
  BLK_CARPET_YELLOW,
  BLK_CARPET_BLUE,
  BLK_CARPET_ORANGE,
  BLK_CARPET_GREEN,
  BLK_CARPET_VIOLET,
  BLK_CARPET_RED_ORANGE,
  BLK_CARPET_YELLOW_ORANGE,
  BLK_CARPET_YELLOW_GREEN,
  BLK_CARPET_BLUE_GREEN,
  BLK_CARPET_BLUE_VIOLET,
  BLK_CARPET_RED_VIOLET,
  /* Biome flora and frozen water: the surface blocks each climate grows,
     plus the three leaf types the tree species carry. */
  BLK_CACTUS,
  BLK_ICE,
  BLK_BAMBOO,
  BLK_SPRUCE_LEAVES,
  BLK_JUNGLE_LEAVES,
  BLK_ACACIA_LEAVES,
  BLK_COUNT
} Block;

/* Saves store one byte per block id, so the enum must never reach 256. */
_Static_assert(BLK_COUNT <= 256, "block ids must fit in a save byte");

/* The climates a world is cut into. Derived from the same noise fields the
 * terrain uses, so a biome never disagrees with the ground under it: water
 * depth first, then the rocky mask for highlands, then a temperature and a
 * humidity field for the rest. */
typedef enum {
  BI_OCEAN = 0, /* deep water: the swimmers live here */
  BI_BEACH,     /* the sand ring at the water line */
  BI_DESERT,
  BI_SAVANNA,
  BI_PLAINS,
  BI_FOREST,
  BI_JUNGLE,
  BI_TAIGA,
  BI_HIGHLANDS,
  BI_COUNT
} Biome;

/* Face order used by the mesher, the block table, and the models. */
enum { FACE_XP = 0, FACE_XM, FACE_YP, FACE_YM, FACE_ZP, FACE_ZM, FACE_COUNT };

/* Inventory tabs. The inventory screen and the picker are generated from this,
 * so a new block only needs a category here to show up everywhere. */
enum BlockCategory {
  CAT_NATURAL, /* grass, dirt, log: what the world is made of */
  CAT_COLOR,   /* the dye wheel and the greys */
  CAT_WOOD,    /* every wood type, in every shape */
  CAT_STONE,   /* sandstone, terracotta, concrete, marble, mossy, snow, clay */
  CAT_GLASS,   /* clear and stained glass, panes */
  CAT_VEG,     /* plants: never solid, some only placeable on ground */
  CAT_LIGHT,   /* self-lit decoration: torches, lanterns, candles, lamps */
  CAT_BUILD,   /* architecture: stairs, slabs, walls, fences, pillars, roofs */
  CAT_COUNT
};

/* The geometry the mesher emits instead of a full cube. Orientation of the
 * panes and stairs is derived from the neighbours at mesh time, never stored,
 * so saves stay one byte per voxel. */
enum BlockShape {
  SHAPE_FULL,
  SHAPE_SLAB,  /* bottom half of the cube */
  SHAPE_CROSS, /* a tuft of alpha-tested blades: grass, flowers */
  SHAPE_TORCH, /* slim prism body with crossed flame cards above it */
  SHAPE_PANE,  /* a thin plate between the connected sides */
  SHAPE_STAIR, /* bottom half plus a raised half on one side */
  SHAPE_FENCE, /* centre post plus rails to the connected sides */
  SHAPE_VINE,  /* a quad on every solid side face it hangs from */
  SHAPE_POT,   /* small tapered box resting on the ground */
  SHAPE_WALL,  /* narrow shaft with a cap: garden walls */
  SHAPE_PILLAR,/* round-ish column: shaft plus cap */
  SHAPE_GATE,  /* fence gate: open and closed ids */
  SHAPE_DOOR,  /* two cells tall: open and closed ids */
  SHAPE_LAMP,  /* pole and head, or a body on a chain when hanging */
  SHAPE_CARPET,/* a thin rug on the floor */
  SHAPE_PAINT, /* a flat quad clinging to a solid side face */
  SHAPE_COUNT
};

typedef struct {
  const char *name;
  uint8_t tile[FACE_COUNT];
  uint8_t solid;    /* stops the player and animals */
  uint8_t opaque;   /* hides the neighbour face and darkens ambient occlusion */
  uint8_t cutout;   /* draws in the alpha-tested pass (leaves) */
  uint8_t liquid;   /* drawn in the blended pass */
  uint8_t category; /* BlockCategory: the inventory tab this block lives in */
  uint8_t shape;    /* BlockShape */
  uint8_t blend;    /* drawn in the glass sub-pass: blended, depth writing */
  uint8_t emit;     /* self-lit decoration: baked at full brightness */
  uint8_t place_on; /* 1: solid below; 2: solid side; 3: solid above */
  uint8_t hidden;   /* 1: state id of another block, kept out of the inventory */
} BlockInfo;

extern const BlockInfo k_blocks[BLK_COUNT];

typedef struct Chunk {
  uint8_t *v; /* CHUNK_XZ * CHUNK_XZ * height voxels, NULL until generated */
  uint8_t gen;
  uint8_t dirty; /* mesh needs rebuilding */
  uint8_t has_mesh;
  int16_t top;   /* highest solid voxel + 1, for culling and remesh bounds */
} Chunk;

/* Voxel edits are stored as a sparse log: the base terrain is reproducible
 * from the seed, so a save only has to carry what the player changed. The map
 * lives on the World, not on the chunks, so an edit survives its chunk being
 * unloaded and re-generated later. */
typedef struct {
  uint64_t key; /* 0 = free slot, UINT64_MAX = tombstone */
  uint8_t val;  /* block id */
} DeltaSlot;

typedef struct {
  DeltaSlot *slots;
  int cap, mask, count;
  int used; /* occupied + tombstoned slots, what decides a rehash */
} DeltaMap;

typedef struct World {
  WorldPreset preset;
  const WorldSpec *spec;
  uint32_t seed;
  int gx, gz, height, water_y;
  Chunk *chunks;
  DeltaMap deltas;
  int gen_count; /* chunks generated so far, for the load meter */
} World;

bool world_init(World *w, WorldPreset preset, uint32_t seed);
void world_free(World *w);

static inline bool world_inb(const World *w, int x, int y, int z) {
  return x >= 0 && y >= 0 && z >= 0 && x < w->spec->sx && y < w->height && z < w->spec->sz;
}
static inline int chunk_index(const World *w, int cx, int cz) { return cz * w->gx + cx; }
static inline bool chunk_inb(const World *w, int cx, int cz) {
  return cx >= 0 && cz >= 0 && cx < w->gx && cz < w->gz;
}
Chunk *world_chunk(const World *w, int cx, int cz);

Block world_get(const World *w, int x, int y, int z); /* AIR outside the box */

/* The climate at a column. Pure function of the seed: generation, the single
 * voxel mirror and the herd all ask it and always get the same answer. */
Biome world_biome_at(const World *w, int x, int z);

/* The face a stair rises towards: the first opaque horizontal neighbour, or
   +x when there is none. Shared by the mesher and player collision so a
   stair's hitbox always matches its geometry. */
int world_stair_rise(const World *w, int x, int y, int z, Block self);

/* The face an oriented stair id rises on, or -1 for the legacy base ids. */
int world_stair_face(Block self);

/* The stair variant whose open side faces a player looking along yaw. */
Block world_stair_orient(Block base, float yaw);
void world_set(World *w, int x, int y, int z, Block b);
bool world_solid_at(const World *w, int x, int y, int z);
bool world_opaque_at(const World *w, int x, int y, int z);

/* Streaming. */
bool world_generate_chunk(World *w, int cx, int cz);
bool world_chunk_ready(const World *w, int cx, int cz);
bool world_neighbours_ready(const World *w, int cx, int cz);
int world_surface_y(const World *w, int x, int z); /* deterministic terrain top */

/* Voxel DDA ray. Returns true when a solid or liquid block is hit within
 * max_dist; hit is the surface point, normal the face it entered through.
 * ignore_water lets the ray pass through water: the third-person camera uses
 * it so a lake behind the fox never shoves the eye forward. */
bool world_raycast(const World *w, vec3 origin, vec3 dir, float max_dist, vec3 *hit, vec3 *normal,
                   Block *block, bool ignore_water);
Block world_raycast_target(const World *w, vec3 origin, vec3 dir, float max_dist, vec3 *hit,
                           vec3 *normal, int *bx, int *by, int *bz, int *nx, int *ny, int *nz,
                           bool ignore_water);

/* Change log, used by save/load. The log holds one entry per voxel the player
 * changed away from what the generator would produce; putting the generated
 * block back drops the entry again. world_set keeps it in step, so nothing
 * outside world.c needs to call these - except load, which fills the log
 * before any terrain is generated (see world_edits_suppress). */
void world_deltas_reset(World *w);
bool world_deltas_put(World *w, int x, int y, int z, Block b);
bool world_deltas_get(const World *w, int x, int y, int z, Block *out);
void world_deltas_del(World *w, int x, int y, int z);
int world_delta_count(const World *w);
/* Turn off the automatic bookkeeping in world_set while a save is being
 * replayed. Deltas are applied by hand at generation time instead. */
void world_edits_suppress(World *w, bool on);
/* Iterate the log for saving. Call start, then next until it returns false. */
void world_deltas_iter_start(const World *w, int *cursor);
bool world_deltas_next(const World *w, int *cursor, int *x, int *y, int *z, Block *b);

/* Highest spawnable, dry spot near the middle of the map. */
void world_find_spawn(const World *w, float out[3]);

#endif /* FOX_WORLD_H */
