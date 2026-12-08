#include "world.h"
#include "atlas.h"
#include "mesher.h"
#include "noise.h"
#include "util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ALL6(t) {t, t, t, t, t, t}

const BlockInfo k_blocks[BLK_COUNT] = {
    [BLK_AIR] = {"AIR", ALL6(0), 0, 0, 0, 0},
    [BLK_RED] = {"RED", ALL6(TL_RED), 1, 1, 0, 0, CAT_COLOR},
    [BLK_YELLOW] = {"YELLOW", ALL6(TL_YELLOW), 1, 1, 0, 0, CAT_COLOR},
    [BLK_BLUE] = {"BLUE", ALL6(TL_BLUE), 1, 1, 0, 0, CAT_COLOR},
    [BLK_ORANGE] = {"ORANGE", ALL6(TL_ORANGE), 1, 1, 0, 0, CAT_COLOR},
    [BLK_GREEN] = {"GREEN", ALL6(TL_GREEN), 1, 1, 0, 0, CAT_COLOR},
    [BLK_VIOLET] = {"VIOLET", ALL6(TL_VIOLET), 1, 1, 0, 0, CAT_COLOR},
    [BLK_RED_ORANGE] = {"RED-ORANGE", ALL6(TL_RED_ORANGE), 1, 1, 0, 0, CAT_COLOR},
    [BLK_YELLOW_ORANGE] = {"YEL-ORANGE", ALL6(TL_YELLOW_ORANGE), 1, 1, 0, 0, CAT_COLOR},
    [BLK_YELLOW_GREEN] = {"YEL-GREEN", ALL6(TL_YELLOW_GREEN), 1, 1, 0, 0, CAT_COLOR},
    [BLK_BLUE_GREEN] = {"BLUE-GREEN", ALL6(TL_BLUE_GREEN), 1, 1, 0, 0, CAT_COLOR},
    [BLK_BLUE_VIOLET] = {"BLUE-VIOLET", ALL6(TL_BLUE_VIOLET), 1, 1, 0, 0, CAT_COLOR},
    [BLK_RED_VIOLET] = {"RED-VIOLET", ALL6(TL_RED_VIOLET), 1, 1, 0, 0, CAT_COLOR},
    [BLK_GRASS] = {"GRASS",
                   {TL_GRASS_SIDE, TL_GRASS_SIDE, TL_GRASS_TOP, TL_DIRT, TL_GRASS_SIDE, TL_GRASS_SIDE},
                   1, 1, 0, 0},
    [BLK_DIRT] = {"DIRT", ALL6(TL_DIRT), 1, 1, 0, 0},
    [BLK_LOG] = {"OAK LOG",
                 {TL_LOG_SIDE, TL_LOG_SIDE, TL_LOG_TOP, TL_LOG_TOP, TL_LOG_SIDE, TL_LOG_SIDE},
                 1, 1, 0, 0},
    [BLK_PLANK] = {"OAK PLANK", ALL6(TL_PLANK), 1, 1, 0, 0, CAT_WOOD},
    [BLK_LEAVES] = {"LEAVES", ALL6(TL_LEAVES), 1, 0, 1, 0},
    [BLK_STONE] = {"STONE", ALL6(TL_STONE), 1, 1, 0, 0, CAT_STONE},
    [BLK_COBBLE] = {"COBBLE", ALL6(TL_COBBLE), 1, 1, 0, 0, CAT_STONE},
    [BLK_SLATE] = {"SLATE", ALL6(TL_SLATE), 1, 1, 0, 0, CAT_STONE},
    [BLK_SAND] = {"SAND", ALL6(TL_SAND), 1, 1, 0, 0},
    [BLK_WATER] = {"WATER", ALL6(TL_WATER), 0, 0, 0, 1},
    [BLK_WHITE] = {"WHITE", ALL6(TL_BLK_WHITE), 1, 1, 0, 0, CAT_COLOR},
    [BLK_BLACK] = {"BLACK", ALL6(TL_BLK_BLACK), 1, 1, 0, 0, CAT_COLOR},
    [BLK_LGRAY] = {"LIGHT GRAY", ALL6(TL_BLK_LGRAY), 1, 1, 0, 0, CAT_COLOR},
    [BLK_DGRAY] = {"DARK GRAY", ALL6(TL_BLK_DGRAY), 1, 1, 0, 0, CAT_COLOR},
    [BLK_CONC_WHITE] = {"WHITE CONCRETE", ALL6(TL_CONC_WHITE), 1, 1, 0, 0, CAT_STONE},
    [BLK_CONC_BLACK] = {"BLACK CONCRETE", ALL6(TL_CONC_BLACK), 1, 1, 0, 0, CAT_STONE},
    [BLK_CONC_LGRAY] = {"LIGHT GRAY CONCRETE", ALL6(TL_CONC_LGRAY), 1, 1, 0, 0, CAT_STONE},
    [BLK_CONC_DGRAY] = {"DARK GRAY CONCRETE", ALL6(TL_CONC_DGRAY), 1, 1, 0, 0, CAT_STONE},
    [BLK_OAK_SLAB] = {"OAK SLAB", ALL6(TL_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_SLAB},
    [BLK_OAK_STAIR] = {"OAK STAIR", ALL6(TL_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR},
    [BLK_OAK_FENCE] = {"OAK FENCE", ALL6(TL_PLANK), 1, 0, 0, 0, CAT_WOOD, SHAPE_FENCE},
    [BLK_BIRCH_LOG] = {
        "BIRCH LOG",
        {TL_BIRCH_SIDE, TL_BIRCH_SIDE, TL_BIRCH_TOP, TL_BIRCH_TOP, TL_BIRCH_SIDE, TL_BIRCH_SIDE},
        1, 1, 0, 0, CAT_NATURAL},
    [BLK_BIRCH_PLANK] = {"BIRCH PLANK", ALL6(TL_BIRCH_PLANK), 1, 1, 0, 0, CAT_WOOD},
    [BLK_BIRCH_SLAB] = {"BIRCH SLAB", ALL6(TL_BIRCH_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_SLAB},
    [BLK_BIRCH_STAIR] = {"BIRCH STAIR", ALL6(TL_BIRCH_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR},
    [BLK_BIRCH_FENCE] = {"BIRCH FENCE", ALL6(TL_BIRCH_PLANK), 1, 0, 0, 0, CAT_WOOD, SHAPE_FENCE},
    [BLK_SPRUCE_LOG] = {
        "SPRUCE LOG",
        {TL_SPRUCE_SIDE, TL_SPRUCE_SIDE, TL_SPRUCE_TOP, TL_SPRUCE_TOP, TL_SPRUCE_SIDE,
         TL_SPRUCE_SIDE},
        1, 1, 0, 0, CAT_NATURAL},
    [BLK_SPRUCE_PLANK] = {"SPRUCE PLANK", ALL6(TL_SPRUCE_PLANK), 1, 1, 0, 0, CAT_WOOD},
    [BLK_SPRUCE_SLAB] = {"SPRUCE SLAB", ALL6(TL_SPRUCE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_SLAB},
    [BLK_SPRUCE_STAIR] = {"SPRUCE STAIR", ALL6(TL_SPRUCE_PLANK), 1, 1, 0, 0, CAT_WOOD,
                          SHAPE_STAIR},
    [BLK_SPRUCE_FENCE] = {"SPRUCE FENCE", ALL6(TL_SPRUCE_PLANK), 1, 0, 0, 0, CAT_WOOD,
                          SHAPE_FENCE},
    [BLK_JUNGLE_LOG] = {
        "JUNGLE LOG",
        {TL_JUNGLE_SIDE, TL_JUNGLE_SIDE, TL_JUNGLE_TOP, TL_JUNGLE_TOP, TL_JUNGLE_SIDE,
         TL_JUNGLE_SIDE},
        1, 1, 0, 0, CAT_NATURAL},
    [BLK_JUNGLE_PLANK] = {"JUNGLE PLANK", ALL6(TL_JUNGLE_PLANK), 1, 1, 0, 0, CAT_WOOD},
    [BLK_JUNGLE_SLAB] = {"JUNGLE SLAB", ALL6(TL_JUNGLE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_SLAB},
    [BLK_JUNGLE_STAIR] = {"JUNGLE STAIR", ALL6(TL_JUNGLE_PLANK), 1, 1, 0, 0, CAT_WOOD,
                          SHAPE_STAIR},
    [BLK_JUNGLE_FENCE] = {"JUNGLE FENCE", ALL6(TL_JUNGLE_PLANK), 1, 0, 0, 0, CAT_WOOD,
                          SHAPE_FENCE},
    [BLK_ACACIA_LOG] = {
        "ACACIA LOG",
        {TL_ACACIA_SIDE, TL_ACACIA_SIDE, TL_ACACIA_TOP, TL_ACACIA_TOP, TL_ACACIA_SIDE,
         TL_ACACIA_SIDE},
        1, 1, 0, 0, CAT_NATURAL},
    [BLK_ACACIA_PLANK] = {"ACACIA PLANK", ALL6(TL_ACACIA_PLANK), 1, 1, 0, 0, CAT_WOOD},
    [BLK_ACACIA_SLAB] = {"ACACIA SLAB", ALL6(TL_ACACIA_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_SLAB},
    [BLK_ACACIA_STAIR] = {"ACACIA STAIR", ALL6(TL_ACACIA_PLANK), 1, 1, 0, 0, CAT_WOOD,
                          SHAPE_STAIR},
    [BLK_ACACIA_FENCE] = {"ACACIA FENCE", ALL6(TL_ACACIA_PLANK), 1, 0, 0, 0, CAT_WOOD,
                          SHAPE_FENCE},
    [BLK_DARK_LOG] = {
        "DARK OAK LOG",
        {TL_DARK_SIDE, TL_DARK_SIDE, TL_DARK_TOP, TL_DARK_TOP, TL_DARK_SIDE, TL_DARK_SIDE},
        1, 1, 0, 0, CAT_NATURAL},
    [BLK_DARK_PLANK] = {"DARK OAK PLANK", ALL6(TL_DARK_PLANK), 1, 1, 0, 0, CAT_WOOD},
    [BLK_DARK_SLAB] = {"DARK OAK SLAB", ALL6(TL_DARK_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_SLAB},
    [BLK_DARK_STAIR] = {"DARK OAK STAIR", ALL6(TL_DARK_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR},
    [BLK_DARK_FENCE] = {"DARK OAK FENCE", ALL6(TL_DARK_PLANK), 1, 0, 0, 0, CAT_WOOD, SHAPE_FENCE},
    /* Glass: see-through, never opaque (neighbours stay drawn and AO stays
     * bright), drawn in the blended sub-pass; panes are the same stain. */
    [BLK_GLASS] = {"GLASS", ALL6(TL_GLASS), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_PANE] = {"GLASS PANE", ALL6(TL_GLASS), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_WHITE] = {"WHITE STAINED GLASS", ALL6(TL_GLASS_WHITE), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_WHITE_PANE] = {"WHITE STAINED GLASS PANE", ALL6(TL_GLASS_WHITE), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_BLACK] = {"BLACK STAINED GLASS", ALL6(TL_GLASS_BLACK), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_BLACK_PANE] = {"BLACK STAINED GLASS PANE", ALL6(TL_GLASS_BLACK), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_RED] = {"RED STAINED GLASS", ALL6(TL_GLASS_RED), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_RED_PANE] = {"RED STAINED GLASS PANE", ALL6(TL_GLASS_RED), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_YELLOW] = {"YELLOW STAINED GLASS", ALL6(TL_GLASS_YELLOW), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_YELLOW_PANE] = {"YELLOW STAINED GLASS PANE", ALL6(TL_GLASS_YELLOW), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_BLUE] = {"BLUE STAINED GLASS", ALL6(TL_GLASS_BLUE), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_BLUE_PANE] = {"BLUE STAINED GLASS PANE", ALL6(TL_GLASS_BLUE), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_ORANGE] = {"ORANGE STAINED GLASS", ALL6(TL_GLASS_ORANGE), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_ORANGE_PANE] = {"ORANGE STAINED GLASS PANE", ALL6(TL_GLASS_ORANGE), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_GREEN] = {"GREEN STAINED GLASS", ALL6(TL_GLASS_GREEN), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_GREEN_PANE] = {"GREEN STAINED GLASS PANE", ALL6(TL_GLASS_GREEN), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_VIOLET] = {"VIOLET STAINED GLASS", ALL6(TL_GLASS_VIOLET), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_VIOLET_PANE] = {"VIOLET STAINED GLASS PANE", ALL6(TL_GLASS_VIOLET), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_RED_ORANGE] = {"RED-ORANGE STAINED GLASS", ALL6(TL_GLASS_RED_ORANGE), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_RED_ORANGE_PANE] = {"RED-ORANGE STAINED GLASS PANE", ALL6(TL_GLASS_RED_ORANGE), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_YELLOW_ORANGE] = {"YELLOW-ORANGE STAINED GLASS", ALL6(TL_GLASS_YELLOW_ORANGE), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_YELLOW_ORANGE_PANE] = {"YELLOW-ORANGE STAINED GLASS PANE", ALL6(TL_GLASS_YELLOW_ORANGE), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_YELLOW_GREEN] = {"YELLOW-GREEN STAINED GLASS", ALL6(TL_GLASS_YELLOW_GREEN), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_YELLOW_GREEN_PANE] = {"YELLOW-GREEN STAINED GLASS PANE", ALL6(TL_GLASS_YELLOW_GREEN), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_BLUE_GREEN] = {"BLUE-GREEN STAINED GLASS", ALL6(TL_GLASS_BLUE_GREEN), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_BLUE_GREEN_PANE] = {"BLUE-GREEN STAINED GLASS PANE", ALL6(TL_GLASS_BLUE_GREEN), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_BLUE_VIOLET] = {"BLUE-VIOLET STAINED GLASS", ALL6(TL_GLASS_BLUE_VIOLET), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_BLUE_VIOLET_PANE] = {"BLUE-VIOLET STAINED GLASS PANE", ALL6(TL_GLASS_BLUE_VIOLET), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    [BLK_GLASS_RED_VIOLET] = {"RED-VIOLET STAINED GLASS", ALL6(TL_GLASS_RED_VIOLET), 1, 0, 0, 0, CAT_GLASS, SHAPE_FULL, 1, 0, 0},
    [BLK_GLASS_RED_VIOLET_PANE] = {"RED-VIOLET STAINED GLASS PANE", ALL6(TL_GLASS_RED_VIOLET), 1, 0, 0, 0, CAT_GLASS, SHAPE_PANE, 1, 0, 0},
    /* Vegetation: alpha-tested sprites that walk straight through. Plants
     * need a surface (place_on 1); vines cling to a solid side (place_on 2).
     * Leaves are placeable cubes: solid, but never opaque. */
    [BLK_SHORT_GRASS] = {"SHORT GRASS", ALL6(TL_V_GRASS), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_TALL_GRASS] = {"TALL GRASS", ALL6(TL_V_TALL_GRASS), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_FERN] = {"FERN", ALL6(TL_V_FERN), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_BUSH] = {"BUSH", ALL6(TL_V_BUSH), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_FLOWER_RED] = {"RED FLOWER", ALL6(TL_V_FLOWER_RED), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_FLOWER_YELLOW] = {"YELLOW FLOWER", ALL6(TL_V_FLOWER_YELLOW), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_TALL_FLOWER] = {"TALL FLOWER", ALL6(TL_V_TALL_FLOWER), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_MUSHROOM_RED] = {"RED MUSHROOM", ALL6(TL_V_MUSHROOM_RED), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_MUSHROOM_BROWN] = {"BROWN MUSHROOM", ALL6(TL_V_MUSHROOM_BROWN), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_SAPLING] = {"SAPLING", ALL6(TL_V_SAPLING), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_VINE] = {"VINE", ALL6(TL_V_VINE), 0, 0, 1, 0, CAT_VEG, SHAPE_VINE, 0, 0, 2},
    [BLK_OAK_LEAVES] = {"OAK LEAVES", ALL6(TL_LEAVES), 1, 0, 1, 0, CAT_NATURAL, SHAPE_FULL, 0, 0, 0},
    [BLK_BIRCH_LEAVES] = {"BIRCH LEAVES", ALL6(TL_LEAVES_BIRCH), 1, 0, 1, 0, CAT_NATURAL, SHAPE_FULL, 0, 0, 0},
    [BLK_SPRUCE_LEAVES] = {"SPRUCE LEAVES", ALL6(TL_LEAVES_SPRUCE), 1, 0, 1, 0, CAT_NATURAL},
    [BLK_JUNGLE_LEAVES] = {"JUNGLE LEAVES", ALL6(TL_LEAVES_JUNGLE), 1, 0, 1, 0, CAT_NATURAL},
    [BLK_ACACIA_LEAVES] = {"ACACIA LEAVES", ALL6(TL_LEAVES_ACACIA), 1, 0, 1, 0, CAT_NATURAL},
    [BLK_CACTUS] = {"CACTUS", ALL6(TL_CACTUS), 1, 1, 0, 0, CAT_NATURAL, SHAPE_FULL, 0, 0, 1},
    [BLK_ICE] = {"ICE", ALL6(TL_ICE), 1, 1, 0, 0, CAT_NATURAL},
    [BLK_BAMBOO] = {"BAMBOO", ALL6(TL_BAMBOO), 0, 0, 1, 0, CAT_VEG, SHAPE_CROSS, 0, 0, 1},
    [BLK_FLOWER_POT] = {"FLOWER POT", ALL6(TL_V_POT), 0, 0, 1, 0, CAT_VEG, SHAPE_POT, 0, 0, 1},
    [BLK_SANDSTONE] = {"SANDSTONE", ALL6(TL_SANDSTONE), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_RED_SANDSTONE] = {"RED SANDSTONE", ALL6(TL_RED_SANDSTONE), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_TERRACOTTA] = {"TERRACOTTA", ALL6(TL_TERRACOTTA), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_MARBLE] = {"MARBLE", ALL6(TL_MARBLE), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_POLISHED_STONE] = {"POLISHED STONE", ALL6(TL_POLISHED_STONE), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_MOSSY_STONE] = {"MOSSY STONE", ALL6(TL_MOSSY_STONE), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_MOSSY_BRICKS] = {"MOSSY BRICKS", ALL6(TL_MOSSY_BRICKS), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_CRACKED_BRICKS] = {"CRACKED BRICKS", ALL6(TL_CRACKED_BRICKS), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_SNOW] = {"SNOW", ALL6(TL_SNOW), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_CLAY] = {"CLAY", ALL6(TL_CLAY), 1, 1, 0, 0, CAT_STONE, SHAPE_FULL, 0, 0, 0},
    [BLK_STONE_STAIRS] = {"STONE STAIRS", ALL6(TL_STONE_BRICK), 1, 1, 0, 0, CAT_BUILD, SHAPE_STAIR, 0, 0, 0},
    [BLK_STONE_SLAB] = {"STONE SLAB", ALL6(TL_STONE_BRICK), 1, 1, 0, 0, CAT_BUILD, SHAPE_SLAB, 0, 0, 0},
    [BLK_STONE_WALL] = {"STONE WALL", ALL6(TL_COBBLE), 1, 0, 0, 0, CAT_BUILD, SHAPE_WALL, 0, 0, 0},
    [BLK_PILLAR] = {"PILLAR", ALL6(TL_STONE), 1, 0, 0, 0, CAT_BUILD, SHAPE_PILLAR, 0, 0, 0},
    [BLK_COLUMN] = {"COLUMN", ALL6(TL_MARBLE), 1, 0, 0, 0, CAT_BUILD, SHAPE_PILLAR, 0, 0, 0},
    [BLK_GATE] = {"WOOD GATE", ALL6(TL_GATE), 1, 0, 1, 0, CAT_BUILD, SHAPE_GATE, 0, 0, 0},
    [BLK_GATE_OPEN] = {"WOOD GATE OPEN", ALL6(TL_GATE), 0, 0, 1, 0, CAT_BUILD, SHAPE_GATE, 0, 0, 0},
    [BLK_DOOR] = {"WOOD DOOR", {TL_DOOR_BOT, TL_DOOR_TOP, TL_DOOR_BOT, TL_DOOR_BOT, TL_DOOR_BOT, TL_DOOR_BOT}, 1, 0, 0, 0, CAT_BUILD, SHAPE_DOOR, 0, 0, 0},
    [BLK_DOOR_OPEN] = {"WOOD DOOR OPEN", {TL_DOOR_BOT, TL_DOOR_TOP, TL_DOOR_BOT, TL_DOOR_BOT, TL_DOOR_BOT, TL_DOOR_BOT}, 0, 0, 0, 0, CAT_BUILD, SHAPE_DOOR, 0, 0, 0},
    [BLK_TORCH] = {"TORCH", ALL6(TL_TORCH), 0, 0, 1, 0, CAT_LIGHT, SHAPE_TORCH, 0, 1, 1},
    [BLK_CANDLE] = {"CANDLE", ALL6(TL_CANDLE), 0, 0, 1, 0, CAT_LIGHT, SHAPE_TORCH, 0, 1, 1},
    [BLK_LANTERN] = {"LANTERN", ALL6(TL_LANTERN), 1, 0, 0, 0, CAT_LIGHT, SHAPE_LAMP, 0, 1, 1},
    [BLK_HANGING_LANTERN] = {"HANGING LANTERN", ALL6(TL_HANGING_LANTERN), 1, 0, 0, 0, CAT_LIGHT, SHAPE_LAMP, 0, 1, 3},
    [BLK_STREET_LAMP] = {"STREET LAMP", ALL6(TL_STREET_LAMP), 1, 0, 0, 0, CAT_LIGHT, SHAPE_LAMP, 0, 1, 1},
    [BLK_CARPET] = {"RED CARPET", ALL6(TL_CARPET), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_WHITE] = {"WHITE CARPET", ALL6(TL_CARPET_WHITE), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_BLACK] = {"BLACK CARPET", ALL6(TL_CARPET_BLACK), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_LGRAY] = {"LIGHT GREY CARPET", ALL6(TL_CARPET_LGRAY), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_DGRAY] = {"GREY CARPET", ALL6(TL_CARPET_DGRAY), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_YELLOW] = {"YELLOW CARPET", ALL6(TL_CARPET_YELLOW), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_BLUE] = {"BLUE CARPET", ALL6(TL_CARPET_BLUE), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_ORANGE] = {"ORANGE CARPET", ALL6(TL_CARPET_ORANGE), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_GREEN] = {"GREEN CARPET", ALL6(TL_CARPET_GREEN), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_VIOLET] = {"VIOLET CARPET", ALL6(TL_CARPET_VIOLET), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_RED_ORANGE] = {"RED ORANGE CARPET", ALL6(TL_CARPET_RED_ORANGE), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_YELLOW_ORANGE] = {"YELLOW ORANGE CARPET", ALL6(TL_CARPET_YELLOW_ORANGE), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_YELLOW_GREEN] = {"YELLOW GREEN CARPET", ALL6(TL_CARPET_YELLOW_GREEN), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_BLUE_GREEN] = {"BLUE GREEN CARPET", ALL6(TL_CARPET_BLUE_GREEN), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_BLUE_VIOLET] = {"BLUE VIOLET CARPET", ALL6(TL_CARPET_BLUE_VIOLET), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_CARPET_RED_VIOLET] = {"RED VIOLET CARPET", ALL6(TL_CARPET_RED_VIOLET), 0, 0, 0, 0, CAT_BUILD, SHAPE_CARPET, 0, 0, 1},
    [BLK_PAINTING] = {"PAINTING", ALL6(TL_PAINTING), 0, 0, 0, 0, CAT_BUILD, SHAPE_PAINT, 0, 0, 0},
    [BLK_BOOKSHELF] = {"BOOKSHELF", ALL6(TL_BOOKSHELF), 1, 1, 0, 0, CAT_BUILD, SHAPE_FULL, 0, 0, 0},
    /* Oriented stair states: same look as their base stair, kept out of the
     * inventory. Placement picks the variant whose open side faces the
     * player; the base ids above stay what old saves contain. */
    [BLK_BIRCH_STAIR_XM] = {"BIRCH STAIR", ALL6(TL_BIRCH_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_BIRCH_STAIR_ZP] = {"BIRCH STAIR", ALL6(TL_BIRCH_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_BIRCH_STAIR_ZM] = {"BIRCH STAIR", ALL6(TL_BIRCH_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_SPRUCE_STAIR_XM] = {"SPRUCE STAIR", ALL6(TL_SPRUCE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_SPRUCE_STAIR_ZP] = {"SPRUCE STAIR", ALL6(TL_SPRUCE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_SPRUCE_STAIR_ZM] = {"SPRUCE STAIR", ALL6(TL_SPRUCE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_JUNGLE_STAIR_XM] = {"JUNGLE STAIR", ALL6(TL_JUNGLE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_JUNGLE_STAIR_ZP] = {"JUNGLE STAIR", ALL6(TL_JUNGLE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_JUNGLE_STAIR_ZM] = {"JUNGLE STAIR", ALL6(TL_JUNGLE_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_ACACIA_STAIR_XM] = {"ACACIA STAIR", ALL6(TL_ACACIA_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_ACACIA_STAIR_ZP] = {"ACACIA STAIR", ALL6(TL_ACACIA_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_ACACIA_STAIR_ZM] = {"ACACIA STAIR", ALL6(TL_ACACIA_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_DARK_STAIR_XM] = {"DARK OAK STAIR", ALL6(TL_DARK_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_DARK_STAIR_ZP] = {"DARK OAK STAIR", ALL6(TL_DARK_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_DARK_STAIR_ZM] = {"DARK OAK STAIR", ALL6(TL_DARK_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_OAK_STAIR_XM] = {"OAK STAIR", ALL6(TL_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_OAK_STAIR_ZP] = {"OAK STAIR", ALL6(TL_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_OAK_STAIR_ZM] = {"OAK STAIR", ALL6(TL_PLANK), 1, 1, 0, 0, CAT_WOOD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_STONE_STAIRS_XM] = {"STONE STAIRS", ALL6(TL_STONE_BRICK), 1, 1, 0, 0, CAT_BUILD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_STONE_STAIRS_ZP] = {"STONE STAIRS", ALL6(TL_STONE_BRICK), 1, 1, 0, 0, CAT_BUILD, SHAPE_STAIR, 0, 0, 0, 1},
    [BLK_STONE_STAIRS_ZM] = {"STONE STAIRS", ALL6(TL_STONE_BRICK), 1, 1, 0, 0, CAT_BUILD, SHAPE_STAIR, 0, 0, 0, 1},
};

/* See world.h: one table, two consumers (mesher and collision). */

/* The oriented stair ids and the face each one rises on. The base ids are
 * not here: those keep deriving their rise from the neighbours, which is
 * what old saves were built with. */
static const struct {
  Block id;
  int face;
} k_stair_faces[] = {
    {BLK_BIRCH_STAIR_XM, FACE_XM}, {BLK_BIRCH_STAIR_ZP, FACE_ZP}, {BLK_BIRCH_STAIR_ZM, FACE_ZM},
    {BLK_SPRUCE_STAIR_XM, FACE_XM}, {BLK_SPRUCE_STAIR_ZP, FACE_ZP}, {BLK_SPRUCE_STAIR_ZM, FACE_ZM},
    {BLK_JUNGLE_STAIR_XM, FACE_XM}, {BLK_JUNGLE_STAIR_ZP, FACE_ZP}, {BLK_JUNGLE_STAIR_ZM, FACE_ZM},
    {BLK_ACACIA_STAIR_XM, FACE_XM}, {BLK_ACACIA_STAIR_ZP, FACE_ZP}, {BLK_ACACIA_STAIR_ZM, FACE_ZM},
    {BLK_DARK_STAIR_XM, FACE_XM}, {BLK_DARK_STAIR_ZP, FACE_ZP}, {BLK_DARK_STAIR_ZM, FACE_ZM},
    {BLK_OAK_STAIR_XM, FACE_XM}, {BLK_OAK_STAIR_ZP, FACE_ZP}, {BLK_OAK_STAIR_ZM, FACE_ZM},
    {BLK_STONE_STAIRS_XM, FACE_XM}, {BLK_STONE_STAIRS_ZP, FACE_ZP}, {BLK_STONE_STAIRS_ZM, FACE_ZM},
};

int world_stair_face(Block self) {
  for (unsigned i = 0; i < sizeof k_stair_faces / sizeof k_stair_faces[0]; ++i)
    if (k_stair_faces[i].id == self) return k_stair_faces[i].face;
  return -1;
}

int world_stair_rise(const World *w, int x, int y, int z, Block self) {
  int f = world_stair_face(self);
  if (f >= 0) return f;
  static const int h[4][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
  static const int hf[4] = {FACE_XP, FACE_XM, FACE_ZP, FACE_ZM};
  for (int i = 0; i < 4; ++i) {
    Block nb = world_get(w, x + h[i][0], y + h[i][1], z + h[i][2]);
    if (k_blocks[nb].opaque && nb != self) return hf[i];
  }
  return FACE_XP;
}

/* The stair variant whose open side faces a player looking along yaw: the
 * rise goes away from the player, so the low half lands in front of them.
 * Base ids that have no variants come back unchanged. */
Block world_stair_orient(Block base, float yaw) {
  vec3 d = m4_dir(yaw, 0.0f);
  int face = fabsf(d.x) >= fabsf(d.z) ? (d.x > 0 ? FACE_XP : FACE_XM)
                                      : (d.z > 0 ? FACE_ZP : FACE_ZM);
  if (face == FACE_XP) return base;
  /* Indexed by the face itself, so a face can never reach into the next
   * wood's entry the way a positional var[face - 1] did. */
  static const struct {
    Block base;
    Block var[FACE_COUNT];
  } k_stair_variants[] = {
      {BLK_BIRCH_STAIR,
       {[FACE_XM] = BLK_BIRCH_STAIR_XM, [FACE_ZP] = BLK_BIRCH_STAIR_ZP,
        [FACE_ZM] = BLK_BIRCH_STAIR_ZM}},
      {BLK_SPRUCE_STAIR,
       {[FACE_XM] = BLK_SPRUCE_STAIR_XM, [FACE_ZP] = BLK_SPRUCE_STAIR_ZP,
        [FACE_ZM] = BLK_SPRUCE_STAIR_ZM}},
      {BLK_JUNGLE_STAIR,
       {[FACE_XM] = BLK_JUNGLE_STAIR_XM, [FACE_ZP] = BLK_JUNGLE_STAIR_ZP,
        [FACE_ZM] = BLK_JUNGLE_STAIR_ZM}},
      {BLK_ACACIA_STAIR,
       {[FACE_XM] = BLK_ACACIA_STAIR_XM, [FACE_ZP] = BLK_ACACIA_STAIR_ZP,
        [FACE_ZM] = BLK_ACACIA_STAIR_ZM}},
      {BLK_DARK_STAIR,
       {[FACE_XM] = BLK_DARK_STAIR_XM, [FACE_ZP] = BLK_DARK_STAIR_ZP,
        [FACE_ZM] = BLK_DARK_STAIR_ZM}},
      {BLK_OAK_STAIR,
       {[FACE_XM] = BLK_OAK_STAIR_XM, [FACE_ZP] = BLK_OAK_STAIR_ZP,
        [FACE_ZM] = BLK_OAK_STAIR_ZM}},
      {BLK_STONE_STAIRS,
       {[FACE_XM] = BLK_STONE_STAIRS_XM, [FACE_ZP] = BLK_STONE_STAIRS_ZP,
        [FACE_ZM] = BLK_STONE_STAIRS_ZM}},
  };
  for (unsigned i = 0; i < sizeof k_stair_variants / sizeof k_stair_variants[0]; ++i)
    if (k_stair_variants[i].base == base) return k_stair_variants[i].var[face];
  return base;
}

/* ------------------------------------------------------------------ storage */

/* While a save is being replayed the deltas are filled by hand and applied at
 * generation time, so world_set must not try to record them itself. */
static bool g_suppress_edits = false;

static inline int voxel_index(int x, int y, int z) {
  return (y * CHUNK_XZ + z) * CHUNK_XZ + x;
}

Chunk *world_chunk(const World *w, int cx, int cz) {
  return chunk_inb(w, cx, cz) ? &w->chunks[chunk_index(w, cx, cz)] : NULL;
}

bool world_init(World *w, WorldPreset preset, uint32_t seed) {
  memset(w, 0, sizeof(*w));
  w->preset = preset;
  w->spec = world_spec(preset);
  w->seed = seed ? seed : 1u;
  w->height = w->spec->sy;
  w->water_y = w->spec->water_y;
  w->gx = (w->spec->sx + CHUNK_XZ - 1) / CHUNK_XZ;
  w->gz = (w->spec->sz + CHUNK_XZ - 1) / CHUNK_XZ;
  w->chunks = (Chunk *)calloc((size_t)w->gx * (size_t)w->gz, sizeof(Chunk));
  if (!w->chunks) return false;
  w->deltas.cap = 1024;
  w->deltas.mask = w->deltas.cap - 1;
  w->deltas.slots = (DeltaSlot *)calloc((size_t)w->deltas.cap, sizeof(DeltaSlot));
  if (!w->deltas.slots) {
    free(w->chunks);
    w->chunks = NULL;
    return false;
  }
  fox_log("world %s %dx%dx%d (%d chunks), water line %d, seed %u", w->spec->name, w->spec->sx,
          w->height, w->spec->sz, w->gx * w->gz, w->water_y, w->seed);
  return true;
}

void world_free(World *w) {
  if (!w->chunks) return;
  for (int i = 0; i < w->gx * w->gz; ++i) free(w->chunks[i].v);
  free(w->chunks);
  free(w->deltas.slots);
  memset(w, 0, sizeof(*w));
}

Block world_get(const World *w, int x, int y, int z) {
  if (!world_inb(w, x, y, z)) return BLK_AIR;
  const Chunk *c = &w->chunks[chunk_index(w, x / CHUNK_XZ, z / CHUNK_XZ)];
  if (!c->v) return BLK_AIR;
  return (Block)c->v[voxel_index(x & (CHUNK_XZ - 1), y, z & (CHUNK_XZ - 1))];
}

bool world_solid_at(const World *w, int x, int y, int z) {
  return k_blocks[world_get(w, x, y, z)].solid;
}
bool world_opaque_at(const World *w, int x, int y, int z) {
  return k_blocks[world_get(w, x, y, z)].opaque;
}

/* --------------------------------------------------------------- change log */

/* The key packs x, y and z into one number. It has to be 64 bits: an
 * experimental world is up to 10000 on a side, and (10000 * 80) * 10000 no
 * longer fits in 32. 0 stays reserved for "empty slot". */
static uint64_t delta_key(int x, int y, int z, int sz, int sy) {
  return (uint64_t)x * ((uint64_t)sy * (uint64_t)sz) + (uint64_t)y * (uint64_t)sz +
         (uint64_t)z + 1ull;
}

/* A tombstone keeps the probe chain of everything past an erased slot alive.
 * It is also the largest possible uint64, so no real key can ever equal it. */
#define DELTA_TOMB 0xFFFFFFFFFFFFFFFFull

/* The hash folds both halves of the key together, so high x values in a wide
 * world spread across the table instead of piling onto one bucket. */
static uint32_t delta_hash(uint64_t k) {
  return fox_hash_u32((uint32_t)k ^ (uint32_t)(k >> 32));
}

static bool deltas_grow(DeltaMap *d) {
  int cap = d->cap * 2;
  if (cap > (1 << 22)) return false;
  DeltaSlot *slots = (DeltaSlot *)calloc((size_t)cap, sizeof(DeltaSlot));
  if (!slots) return false;
  int mask = cap - 1;
  for (int i = 0; i < d->cap; ++i) {
    uint64_t k = d->slots[i].key;
    if (k == 0 || k == DELTA_TOMB) continue;
    uint32_t h = delta_hash(k) & (uint32_t)mask;
    while (slots[h].key) h = (h + 1u) & (uint32_t)mask;
    slots[h] = d->slots[i];
  }
  free(d->slots);
  d->slots = slots;
  d->cap = cap;
  d->mask = mask;
  d->used = d->count; /* rehash drops the tombstones */
  return true;
}

void world_deltas_reset(World *w) {
  free(w->deltas.slots);
  w->deltas.cap = 1024;
  w->deltas.mask = 1023;
  w->deltas.count = 0;
  w->deltas.used = 0;
  w->deltas.slots = (DeltaSlot *)calloc((size_t)w->deltas.cap, sizeof(DeltaSlot));
}

static DeltaSlot *delta_slot(World *w, uint64_t k) {
  DeltaMap *d = &w->deltas;
  if (!d->slots) return NULL; /* world_free left the map empty */
  uint32_t h = delta_hash(k) & (uint32_t)d->mask;
  /* remember the first tombstone so a re-add can reuse it */
  DeltaSlot *hole = NULL;
  while (d->slots[h].key != 0 && d->slots[h].key != k) {
    if (d->slots[h].key == DELTA_TOMB && !hole) hole = &d->slots[h];
    h = (h + 1u) & (uint32_t)d->mask;
  }
  return (d->slots[h].key == k) ? &d->slots[h] : (hole ? hole : &d->slots[h]);
}

bool world_deltas_put(World *w, int x, int y, int z, Block b) {
  DeltaMap *d = &w->deltas;
  if (!world_inb(w, x, y, z)) return false;
  uint64_t k = delta_key(x, y, z, w->spec->sz, w->height);
  DeltaSlot *s = delta_slot(w, k);
  if (s->key == k) {
    s->val = (uint8_t)b;
    return true;
  }
  if ((d->used + 1) * 2 > d->cap && !deltas_grow(d)) return false;
  s = delta_slot(w, k); /* grow rehashed the table */
  if (s->key != DELTA_TOMB) d->used++;
  s->key = k;
  s->val = (uint8_t)b;
  d->count++;
  return true;
}

bool world_deltas_get(const World *w, int x, int y, int z, Block *out) {
  const DeltaMap *d = &w->deltas;
  if (!d->count) return false;
  uint64_t k = delta_key(x, y, z, w->spec->sz, w->height);
  uint32_t h = delta_hash(k) & (uint32_t)d->mask;
  while (d->slots[h].key != 0) {
    /* a tombstone is not the end of the chain, keep walking past it */
    if (d->slots[h].key == k) {
      *out = (Block)d->slots[h].val;
      return true;
    }
    h = (h + 1u) & (uint32_t)d->mask;
  }
  return false;
}

void world_deltas_del(World *w, int x, int y, int z) {
  DeltaMap *d = &w->deltas;
  if (!d->count) return;
  uint64_t k = delta_key(x, y, z, w->spec->sz, w->height);
  uint32_t h = delta_hash(k) & (uint32_t)d->mask;
  while (d->slots[h].key != 0) {
    if (d->slots[h].key == k) {
      d->slots[h].key = DELTA_TOMB;
      d->slots[h].val = 0;
      d->count--;
      return;
    }
    h = (h + 1u) & (uint32_t)d->mask;
  }
}

int world_delta_count(const World *w) { return w->deltas.count; }

void world_deltas_iter_start(const World *w, int *cursor) {
  (void)w;
  *cursor = 0;
}

bool world_deltas_next(const World *w, int *cursor, int *x, int *y, int *z, Block *b) {
  const DeltaMap *d = &w->deltas;
  while (*cursor < d->cap) {
    uint64_t k = d->slots[*cursor].key;
    (*cursor)++;
    if (k == 0 || k == DELTA_TOMB) continue;
    uint64_t v = k - 1ull;
    uint64_t sz = (uint64_t)w->spec->sz, sy = (uint64_t)w->height;
    if (z) *z = (int)(v % sz);
    if (y) *y = (int)((v / sz) % sy);
    if (x) *x = (int)(v / (sz * sy));
    if (b) *b = (Block)d->slots[*cursor - 1].val;
    return true;
  }
  return false;
}

void world_edits_suppress(World *w, bool on) {
  (void)w;
  g_suppress_edits = on;
}

/* ------------------------------------------------------------ terrain shape */

static float terrain_height_f(const World *w, float x, float z) {
  float n = fbm2(x * 0.0135f, z * 0.0135f, 4, w->seed);
  float ridge = ridge2(x * 0.0055f, z * 0.0055f, 3, w->seed ^ 0x515a7u);
  float mount = fox_smooth_between(0.58f, 0.92f, ridge) * w->spec->mountain_amt;
  /* Ground has to fall below the water line somewhere, often enough that a player
   * meets it inside the first few hundred steps. The old window was so narrow, and
   * the dig so shallow, that the medium world held a hundred and ninety water
   * voxels in total - a promise of ponds with nothing in it. Wide and shallow wins
   * over narrow and deep: the shores come out as beaches instead of pits. */
  float basin = fox_smooth_between(0.52f, 0.80f, fbm2(x * 0.016f, z * 0.016f, 2, w->seed ^ 0x2a7b3u));
  float h = (float)w->water_y + 2.5f + (n - 0.5f) * w->spec->hill_amt + mount - basin * 11.0f;
  /* Six blocks of depth is the deepest lake and also the floor they all share, so
     no basin can chew through to the bottom of the world. */
  float floor_y = (float)(w->water_y - 6);
  if (h < floor_y) h = floor_y;
  /* a flat apron near the border keeps the visible world edge tidy */
  float ex = fox_minf(x, (float)(w->spec->sx - 1 - x));
  float ez = fox_minf(z, (float)(w->spec->sz - 1 - z));
  float edge = fox_minf(ex, ez);
  if (edge < 6.0f) {
    float k = 1.0f - edge / 6.0f;
    h = fox_lerp(h, (float)(w->water_y + 1), k * k);
  }
  return h;
}

int world_surface_y(const World *w, int x, int z) {
  int h = (int)(terrain_height_f(w, (float)x, (float)z) + 0.5f);
  return fox_clampi(h, 2, w->height - 9);
}

/* ------------------------------------------------------------------ biomes */

/* Temperature and humidity are two fbm fields, widened around the middle:
 * raw 2-octave fbm barely leaves its own centre, which would leave one
 * climate swallowing the map and the rest as rumour. */
static float biome_temp(const World *w, int x, int z) {
  float t = fbm2((float)x * 0.004f, (float)z * 0.004f, 2, w->seed ^ 0x8b105u);
  t = 0.5f + (t - 0.5f) * 1.7f;
  return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}
static float biome_moist(const World *w, int x, int z) {
  float m = fbm2((float)x * 0.0045f + 37.2f, (float)z * 0.0045f - 11.9f, 2, w->seed ^ 0x51de7u);
  m = 0.5f + (m - 0.5f) * 1.7f;
  return m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
}

/* Water first, then the rocky mask the column block already uses for bare
 * stone, then temperature and humidity. Pure function of the seed: the
 * generation pass, the single-voxel mirror and the herd all ask it and get
 * the same answer, so a biome never disagrees with the ground under it. */
/* The rocky mask: where the ground breaks through as bare stone. One helper
 * so the surface dressing, the highlands biome and the tree rule all agree on
 * where rock is; the wide, low-frequency window gives rock in readable
 * patches instead of confetti. */
static float rocky_mask(const World *w, int x, int z) {
  return fox_smooth_between(0.68f, 0.84f,
                            fbm2((float)x * 0.035f, (float)z * 0.035f, 2, w->seed ^ 0x91u));
}

static Biome biome_at_surf(const World *w, int x, int z, int surf) {
  if (surf < w->water_y - 1) return BI_OCEAN;
  if (surf <= w->water_y + 1) return BI_BEACH;
  if (rocky_mask(w, x, z) > 0.5f && surf >= w->water_y + 3) return BI_HIGHLANDS;
  float t = biome_temp(w, x, z), m = biome_moist(w, x, z);
  if (t < 0.40f) return BI_TAIGA;
  if (t > 0.62f) return m < 0.45f ? BI_DESERT : (m > 0.70f ? BI_JUNGLE : BI_SAVANNA);
  return m > 0.52f ? BI_FOREST : BI_PLAINS;
}

Biome world_biome_at(const World *w, int x, int z) {
  return biome_at_surf(w, x, z, world_surface_y(w, x, z));
}

/* How thickly a climate grows trees; zero leaves the floor bare. */
static float biome_tree_mul(Biome b) {
  switch (b) {
  case BI_FOREST: return 1.25f;
  case BI_TAIGA: return 1.1f;
  case BI_JUNGLE: return 1.5f;
  case BI_SAVANNA: return 0.5f;
  case BI_PLAINS: return 0.35f;
  case BI_HIGHLANDS: return 0.45f;
  default: return 0.0f;
  }
}

/* Deterministic cactus and bamboo stands: one hash per column decides whether
 * it grows one and how tall, so the chunk pass and the single-voxel mirror
 * agree without talking to each other. */
static int cactus_height(const World *w, int x, int z) {
  float h = fox_hashf(x, 13, z, w->seed ^ 0xcac7u);
  if (h > 0.022f) return 0;
  return 1 + (int)(fox_hashf(x, 14, z, w->seed ^ 0x5eedu) * 2.0f);
}
static int bamboo_height(const World *w, int x, int z) {
  float h = fox_hashf(x, 15, z, w->seed ^ 0x6a6b7u);
  if (h > 0.05f) return 0;
  return 1 + (int)(fox_hashf(x, 16, z, w->seed ^ 0x7d1ed) * 2.0f);
}

/* Deterministic per-column feature tables, cheap enough to redo every time. */
static int tree_cell_size(void) { return 6; }

typedef struct {
  bool ok;
  int x, z;   /* trunk column */
  int base_y; /* ground level under the trunk */
  int trunk;  /* logs from base_y+1 up */
  Biome bi;   /* climate that grew this tree */
  Block log, leaves;
  int rad;    /* canopy half-width */
  int dy_lo, dy_hi; /* canopy layers around the trunk top */
} TreePlan;

static TreePlan tree_plan_at(const World *w, int cellx, int cellz) {
  TreePlan p;
  memset(&p, 0, sizeof(p));
  int cs = tree_cell_size();
  float jx = fox_hashf(cellx, cellz, 1, w->seed ^ 0x2468acf);
  float jz = fox_hashf(cellx, cellz, 2, w->seed ^ 0x3579bdf);
  p.x = cellx * cs + (int)(jx * (float)(cs - 2)) + 1;
  p.z = cellz * cs + (int)(jz * (float)(cs - 2)) + 1;
  if (p.x < 2 || p.z < 2 || p.x > w->spec->sx - 3 || p.z > w->spec->sz - 3) return p;
  /* the climate decides whether anything grows here, and how thickly */
  p.bi = world_biome_at(w, p.x, p.z);
  float mul = biome_tree_mul(p.bi);
  if (mul <= 0.0f) return p;
  float r = fox_hashf(cellx, cellz, 0, w->seed ^ 0x13579bd);
  if (r > w->spec->tree_density * mul) return p;
  p.base_y = world_surface_y(w, p.x, p.z);
  if (p.base_y <= w->water_y + 1) return p; /* no trees in sand or water */
  /* keep trees off bare rock */
  if (rocky_mask(w, p.x, p.z) > 0.5f)
    return p;
  /* every climate grows its own wood; the shape lives in the plan so the
   * chunk pass and the single-voxel mirror build the same tree */
  float th = fox_hashf(cellx, cellz, 3, w->seed ^ 0xabcd1u);
  switch (p.bi) {
  case BI_TAIGA: /* a tall dark cone of spruce */
    p.log = BLK_SPRUCE_LOG; p.leaves = BLK_SPRUCE_LEAVES;
    p.trunk = 5 + (int)(th * 3.0f);
    p.rad = 2; p.dy_lo = -1; p.dy_hi = 1;
    break;
  case BI_JUNGLE: /* broad canopy on a long trunk */
    p.log = BLK_JUNGLE_LOG; p.leaves = BLK_JUNGLE_LEAVES;
    p.trunk = 5 + (int)(th * 3.0f);
    p.rad = 3; p.dy_lo = -2; p.dy_hi = 2;
    break;
  case BI_SAVANNA: /* flat-topped acacia, low and wide */
    p.log = BLK_ACACIA_LOG; p.leaves = BLK_ACACIA_LEAVES;
    p.trunk = 3 + (int)(th * 2.0f);
    p.rad = 3; p.dy_lo = -1; p.dy_hi = 0;
    break;
  case BI_FOREST: { /* half oak, half birch */
    int species = (int)(fox_hashf(cellx, cellz, 4, w->seed ^ 0x77u) * 2.0f);
    if (species == 1) { p.log = BLK_BIRCH_LOG; p.leaves = BLK_BIRCH_LEAVES; }
    else { p.log = BLK_LOG; p.leaves = BLK_LEAVES; }
    p.trunk = 4 + (int)(th * 3.0f);
    p.rad = 2; p.dy_lo = -2; p.dy_hi = 1;
    break;
  }
  default: /* plains and highlands: lone oaks */
    p.log = BLK_LOG; p.leaves = BLK_LEAVES;
    p.trunk = 4 + (int)(th * 3.0f);
    p.rad = 2; p.dy_lo = -2; p.dy_hi = 1;
    break;
  }
  p.ok = true;
  return p;
}

typedef struct {
  bool ok;
  float x, z, y, r;
  Block b;
} BoulderPlan;

static BoulderPlan boulder_plan_at(const World *w, int cellx, int cellz) {
  BoulderPlan p;
  memset(&p, 0, sizeof(p));
  float r = fox_hashf(cellx, cellz, 0, w->seed ^ 0x5bd1f09u);
  if (r > 0.035f) return p;
  int cs = 9;
  float jx = fox_hashf(cellx, cellz, 1, w->seed ^ 0x33u);
  float jz = fox_hashf(cellx, cellz, 2, w->seed ^ 0x77u);
  p.x = (float)(cellx * cs) + jx * (float)cs;
  p.z = (float)(cellz * cs) + jz * (float)cs;
  if (p.x < 3 || p.z < 3 || p.x > w->spec->sx - 4 || p.z > w->spec->sz - 4) return p;
  int gy = world_surface_y(w, (int)p.x, (int)p.z);
  if (gy <= w->water_y) return p;
  p.y = (float)gy;
  p.r = 1.4f + fox_hashf(cellx, cellz, 3, w->seed ^ 0x99u) * 1.6f;
  p.b = (fox_hashf(cellx, cellz, 4, w->seed ^ 0x111u) < 0.5f) ? BLK_COBBLE : BLK_STONE;
  p.ok = true;
  return p;
}

/* -------------------------------------------------------------- generation */

static void chunk_put(Chunk *c, int height, int lx, int y, int lz, Block b, int *top) {
  if (lx < 0 || lz < 0 || lx >= CHUNK_XZ || lz >= CHUNK_XZ || y < 0 || y >= height) return;
  c->v[voxel_index(lx, y, lz)] = (uint8_t)b;
  if (y + 1 > *top) *top = y + 1;
}

static Block column_block(const World *w, int x, int y, int z, int surf, float rocky, Biome bi) {
  if (y > surf) {
    if (y <= w->water_y)
      return (bi == BI_TAIGA && y == w->water_y) ? BLK_ICE : BLK_WATER;
    return BLK_AIR;
  }
  /* bed is the muddy floor of a lake; beach is the dry shore at or just above
   * the water line. They are mutually exclusive so the beach sandstone band
   * never sneaks under a lake bed. */
  bool bed = surf < w->water_y;
  bool beach = !bed && surf <= w->water_y + 1;

  if (y == surf) {
    if (bed) return BLK_CLAY;
    /* each climate dresses its own ground: sand over the dunes, snow across
     * the taiga, bare stone on the rocky highlands, grass everywhere else */
    if (bi == BI_DESERT) return BLK_SAND;
    if (beach) return BLK_SAND;
    if (bi == BI_TAIGA) return BLK_SNOW;
    if (rocky > 0.5f) return BLK_STONE;
    return BLK_GRASS;
  }
  int depth = surf - y;
  if (bed && depth <= 3) return BLK_CLAY;
  if (bi == BI_DESERT) {
    /* deep sand over a sandstone band, so digging a well hits strata */
    if (depth <= 3) return BLK_SAND;
    if (depth <= 6) return BLK_SANDSTONE;
  } else {
    if (depth <= 2) return (beach || rocky > 0.5f) ? BLK_SAND : BLK_DIRT;
    if (beach && depth <= 4) return BLK_SANDSTONE; /* sandstone band under the shore */
  }
  if (depth <= 4 && rocky > 0.5f) return BLK_COBBLE;
  if (y <= 5) return BLK_SLATE;
  if (depth <= 5 && rocky > 0.5f) return BLK_STONE;
  /* caves: only dug well below the surface so the ground stays walkable */
  if (y >= 3 && depth >= 3) {
    float cave = fbm2((float)(x + z * 7) * 0.055f, (float)(x * 3 - z) * 0.055f, 2, w->seed ^ 0xc0ffeeu);
    float third = noise3((float)x * 0.06f, (float)y * 0.09f, (float)z * 0.06f, w->seed ^ 0x19u);
    if (cave > 0.66f && third > 0.42f && third < 0.62f) return BLK_AIR;
  }
  /* Deep rock: marble runs in veins with mossy stone rimming them. One noise
   * field decides both, so the chunk generator and the single-voxel mirror in
   * generated_block always agree. */
  if (depth > 5) {
    float rock = noise3((float)x * 0.06f, (float)y * 0.09f, (float)z * 0.06f, w->seed ^ 0xd3adcu);
    if (rock > 0.81f) return BLK_MARBLE;
    if (rock > 0.73f) return BLK_MOSSY_STONE;
  }
  return BLK_STONE;
}

/* Tufts and blossoms scattered over open grass columns. Hashed from the
 * column coordinates alone, so the mirror in generated_block and the scatter
 * pass in world_generate_chunk always agree on what stands there. */
static Block surface_plant(const World *w, int x, int z) {
  float h = fox_hashf(x, 3, z, w->seed ^ 0x7e6du);
  if (h < 0.22f) return BLK_SHORT_GRASS;
  if (h < 0.32f) return BLK_TALL_GRASS;
  if (h < 0.36f) return BLK_FERN;
  if (h < 0.38f) return BLK_FLOWER_RED;
  if (h < 0.40f) return BLK_FLOWER_YELLOW;
  if (h < 0.41f) return BLK_MUSHROOM_RED;
  if (h < 0.42f) return BLK_MUSHROOM_BROWN;
  return BLK_AIR;
}

/* ---------------------------------------------------------- edit bookkeeping */

/* The block generation would put at this voxel, ignoring every player edit.
 * Generating the whole chunk is far too expensive to ask for one voxel, so
 * mirror what world_generate_chunk does around a single column: terrain
 * column first, then trees and boulders from the fixed feature grid. Feature
 * placement has an order - generation writes in ascending y and never
 * overwrites - and this mirrors it, which keeps the answer exact for every
 * voxel inside build range (the canopy is 6 voxels tall, so the "lower leaves
 * first" scan below stays short). */
static Block generated_block(const World *w, int x, int y, int z) {
  int surf = world_surface_y(w, x, z);
  float rocky = rocky_mask(w, x, z);
  Biome bi = world_biome_at(w, x, z);
  Block base = column_block(w, x, y, z, surf, rocky, bi);

  const int cs = 6; /* tree_cell_size() */
  for (int tcx = x / cs - 1; tcx <= x / cs + 1; ++tcx) {
    for (int tcz = z / cs - 1; tcz <= z / cs + 1; ++tcz) {
      TreePlan t = tree_plan_at(w, tcx, tcz);
      if (!t.ok) continue;
      int dx = x - t.x, dz = z - t.z;
      if (dx == 0 && dz == 0 && y > t.base_y && y <= t.base_y + t.trunk) return t.log;
      int cy = t.base_y + t.trunk + 1;
      int rad = t.rad;
      int dy = y - cy;
      if (dy < t.dy_lo || dy > t.dy_hi) continue;
      float dd = (float)(dx * dx + dz * dz) + (float)(dy * dy) * 1.5f;
      if (dd > (float)(rad * rad) + 1.5f) continue;
      if (fox_hashf(t.x + dx, cy + dy, t.z + dz, w->seed ^ 0xbeefu) < 0.17f) continue;
      bool blocked = false;
      for (int yy = cy - 2; yy < y && !blocked; ++yy) {
        int by = yy - cy;
        if (by < t.dy_lo || by > t.dy_hi) continue;
        float bd = (float)(dx * dx + dz * dz) + (float)(by * by) * 1.5f;
        if (bd > (float)(rad * rad) + 1.5f) continue;
        if (fox_hashf(t.x + dx, yy, t.z + dz, w->seed ^ 0xbeefu) < 0.17f) continue;
        if (column_block(w, x, yy, z, surf, rocky, bi) != BLK_AIR) blocked = true;
      }
      if (!blocked) return t.leaves;
    }
  }

  const int bs = 9;
  for (int bcx = x / bs - 1; bcx <= x / bs + 1; ++bcx) {
    for (int bcz = z / bs - 1; bcz <= z / bs + 1; ++bcz) {
      BoulderPlan p = boulder_plan_at(w, bcx, bcz);
      if (!p.ok || (int)p.x != x || (int)p.z != z) continue; /* sphere is symmetric in x/z */
      int r = (int)(p.r + 0.5f);
      for (int dy = -1; dy <= r; ++dy) {
        float cy2 = (float)dy - 0.2f;
        if (cy2 * cy2 > p.r * p.r) continue;
        if ((int)p.y + dy + 1 != y) continue;
        /* generation skips a boulder voxel that terrain already filled */
        return (base == BLK_AIR) ? p.b : base;
      }
    }
  }
  /* the desert cactus and the jungle bamboo: same per-column hashes as the
   * chunk pass, checked after the boulder so a rock always wins the spot */
  if (base == BLK_AIR && bi == BI_DESERT) {
    int h = cactus_height(w, x, z);
    if (y > surf && y <= surf + h) return BLK_CACTUS;
  }
  if (base == BLK_AIR && bi == BI_JUNGLE && y > surf && y <= surf + bamboo_height(w, x, z) &&
      column_block(w, x, surf, z, surf, rocky, bi) == BLK_GRASS)
    return BLK_BAMBOO;
  /* a tuft on an open grass column; the scatter pass in world_generate_chunk
   * writes the same rule, so an edit on top of one cancels out cleanly */
  if (y == surf + 1 && base == BLK_AIR &&
      generated_block(w, x, surf, z) == BLK_GRASS)
    return surface_plant(w, x, z);
  return base;
}

/* Called after the voxel changed. Keeps the log free of edits that put back
 * exactly what the generator would have produced, so re-placing a dug-out
 * block leaves no entry behind. */
static void delta_record(World *w, int x, int y, int z, Block b) {
  if (g_suppress_edits) return;
  /* A voxel in a chunk that has not been generated yet holds garbage, so there
   * is nothing to compare against and no mesh to update. Recording it would put
   * an entry in the log whose value equals the untouched terrain anyway. */
  const Chunk *c = world_chunk(w, x / CHUNK_XZ, z / CHUNK_XZ);
  if (!c || !c->gen) return;
  if (generated_block(w, x, y, z) == b) world_deltas_del(w, x, y, z);
  else world_deltas_put(w, x, y, z, b);
}

void world_set(World *w, int x, int y, int z, Block b) {
  if (!world_inb(w, x, y, z)) return;
  Chunk *c = &w->chunks[chunk_index(w, x / CHUNK_XZ, z / CHUNK_XZ)];
  if (!c->v) return;
  int lx = x & (CHUNK_XZ - 1), lz = z & (CHUNK_XZ - 1);
  int idx = voxel_index(lx, y, lz);
  if (c->v[idx] == (uint8_t)b) return;
  c->v[idx] = (uint8_t)b;
  delta_record(w, x, y, z, b);
  if (b != BLK_AIR && y + 1 > c->top) c->top = (int16_t)(y + 1);
  c->dirty = 1;
  /* faces on the seam belong to the neighbour's mesh too */
  if (lx == 0) {
    Chunk *n = world_chunk(w, x / CHUNK_XZ - 1, z / CHUNK_XZ);
    if (n && n->gen) n->dirty = 1;
  }
  if (lx == CHUNK_XZ - 1) {
    Chunk *n = world_chunk(w, x / CHUNK_XZ + 1, z / CHUNK_XZ);
    if (n && n->gen) n->dirty = 1;
  }
  if (lz == 0) {
    Chunk *n = world_chunk(w, x / CHUNK_XZ, z / CHUNK_XZ - 1);
    if (n && n->gen) n->dirty = 1;
  }
  if (lz == CHUNK_XZ - 1) {
    Chunk *n = world_chunk(w, x / CHUNK_XZ, z / CHUNK_XZ + 1);
    if (n && n->gen) n->dirty = 1;
  }
}

/* Replay saved edits that fall inside this column, once terrain and features
 * exist. This is what makes an edit survive its chunk being unloaded and
 * generated again later. */
static void world_apply_edits(World *w, int cx, int cz) {
  if (!w->deltas.count) return;
  Chunk *c = world_chunk(w, cx, cz);
  if (!c || !c->v) return;
  int ox = cx * CHUNK_XZ, oz = cz * CHUNK_XZ;
  int cursor;
  world_deltas_iter_start(w, &cursor);
  int x, y, z;
  Block b;
  while (world_deltas_next(w, &cursor, &x, &y, &z, &b)) {
    if (x < ox || x >= ox + CHUNK_XZ || z < oz || z >= oz + CHUNK_XZ) continue;
    if (y < 0 || y >= w->height) continue;
    c->v[voxel_index(x & (CHUNK_XZ - 1), y, z & (CHUNK_XZ - 1))] = (uint8_t)b;
    if (b != BLK_AIR && y + 1 > c->top) c->top = (int16_t)(y + 1);
  }
}

bool world_generate_chunk(World *w, int cx, int cz) {
  Chunk *c = world_chunk(w, cx, cz);
  if (!c || c->gen) return false;
  size_t bytes = (size_t)CHUNK_XZ * CHUNK_XZ * (size_t)w->height;
  c->v = (uint8_t *)calloc(1, bytes);
  if (!c->v) return false;

  int ox = cx * CHUNK_XZ, oz = cz * CHUNK_XZ;
  int top = 0;
  const int pad = 3; /* trees and boulders overhang the chunk border */

  for (int lx = -pad; lx < CHUNK_XZ + pad; ++lx) {
    int wx = ox + lx;
    if (wx < 0 || wx >= w->spec->sx) continue;
    for (int lz = -pad; lz < CHUNK_XZ + pad; ++lz) {
      int wz = oz + lz;
      if (wz < 0 || wz >= w->spec->sz) continue;
      int surf = world_surface_y(w, wx, wz);
      float rocky = rocky_mask(w, wx, wz);
      Biome bi = biome_at_surf(w, wx, wz, surf);
      for (int y = 0; y <= fox_maxi(surf, w->water_y); ++y) {
        Block b = column_block(w, wx, y, wz, surf, rocky, bi);
        chunk_put(c, w->height, lx, y, lz, b, &top);
      }
    }
  }

  /* features are placed from a fixed grid so the result never depends on the
   * order chunks happen to be generated in */
  int cs = tree_cell_size();
  int c0 = (ox - pad) / cs - 1, c1 = (ox + CHUNK_XZ + pad) / cs + 1;
  int e0 = (oz - pad) / cs - 1, e1 = (oz + CHUNK_XZ + pad) / cs + 1;
  for (int tcx = c0; tcx <= c1; ++tcx) {
    for (int tcz = e0; tcz <= e1; ++tcz) {
      TreePlan t = tree_plan_at(w, tcx, tcz);
      if (!t.ok) continue;
      int lx = t.x - ox, lz = t.z - oz;
      for (int i = 1; i <= t.trunk; ++i) chunk_put(c, w->height, lx, t.base_y + i, lz, t.log, &top);
      int cy = t.base_y + t.trunk + 1;
      int rad = t.rad;
      for (int dy = t.dy_lo; dy <= t.dy_hi; ++dy) {
        for (int dx = -rad; dx <= rad; ++dx) {
          for (int dz = -rad; dz <= rad; ++dz) {
            float dd = (float)(dx * dx + dz * dz) + (float)(dy * dy) * 1.5f;
            if (dd > (float)(rad * rad) + 1.5f) continue;
            if (dx == 0 && dz == 0 && dy < 0) continue; /* trunk column */
            /* ragged silhouette */
            if (fox_hashf(t.x + dx, cy + dy, t.z + dz, w->seed ^ 0xbeefu) < 0.17f) continue;
            if (world_get(w, t.x + dx, cy + dy, t.z + dz) != BLK_AIR) continue;
            chunk_put(c, w->height, lx + dx, cy + dy, lz + dz, t.leaves, &top);
          }
        }
      }
    }
  }

  int bs = 9;
  int b0 = (ox - pad) / bs - 1, b1 = (ox + CHUNK_XZ + pad) / bs + 1;
  int f0 = (oz - pad) / bs - 1, f1 = (oz + CHUNK_XZ + pad) / bs + 1;
  for (int bcx = b0; bcx <= b1; ++bcx) {
    for (int bcz = f0; bcz <= f1; ++bcz) {
      BoulderPlan p = boulder_plan_at(w, bcx, bcz);
      if (!p.ok) continue;
      int r = (int)(p.r + 0.5f);
      for (int dy = -1; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx)
          for (int dz = -r; dz <= r; ++dz) {
            float cx2 = (float)dx, cy2 = (float)dy - 0.2f, cz2 = (float)dz;
            if (cx2 * cx2 + cy2 * cy2 + cz2 * cz2 > p.r * p.r) continue;
            int bx = (int)p.x + dx, by = (int)p.y + dy + 1, bz = (int)p.z + dz;
            if (world_inb(w, bx, by, bz) && world_get(w, bx, by, bz) != BLK_AIR) continue;
            chunk_put(c, w->height, bx - ox, by, bz - oz, p.b, &top);
          }
    }
  }

  /* cactus stands in the desert and bamboo in the jungle, on the open floor:
   * the same per-column hashes the single-voxel mirror reads, placed before
   * the tuft scatter so a stand always wins the spot */
  for (int lx = 0; lx < CHUNK_XZ; ++lx) {
    int wx = ox + lx;
    if (wx < 0 || wx >= w->spec->sx) continue;
    for (int lz = 0; lz < CHUNK_XZ; ++lz) {
      int wz = oz + lz;
      if (wz < 0 || wz >= w->spec->sz) continue;
      Biome bi = world_biome_at(w, wx, wz);
      if (bi != BI_DESERT && bi != BI_JUNGLE) continue;
      int surf = world_surface_y(w, wx, wz);
      if (bi == BI_DESERT) {
        int h = cactus_height(w, wx, wz);
        for (int i = 1; i <= h && surf + i < w->height; ++i)
          if (world_get(w, wx, surf + i, wz) == BLK_AIR)
            chunk_put(c, w->height, lx, surf + i, lz, BLK_CACTUS, &top);
      } else {
        if (world_get(w, wx, surf, wz) != BLK_GRASS) continue;
        int h = bamboo_height(w, wx, wz);
        for (int i = 1; i <= h && surf + i < w->height; ++i)
          if (world_get(w, wx, surf + i, wz) == BLK_AIR)
            chunk_put(c, w->height, lx, surf + i, lz, BLK_BAMBOO, &top);
      }
    }
  }

  /* scatter tufts over open grass columns, after trees and boulders so a
   * trunk or a rock always wins the spot */
  for (int lx = 0; lx < CHUNK_XZ; ++lx) {
    int wx = ox + lx;
    if (wx < 0 || wx >= w->spec->sx) continue;
    for (int lz = 0; lz < CHUNK_XZ; ++lz) {
      int wz = oz + lz;
      if (wz < 0 || wz >= w->spec->sz) continue;
      int surf = world_surface_y(w, wx, wz);
      if (surf + 1 >= w->height) continue;
      if (world_get(w, wx, surf + 1, wz) != BLK_AIR) continue;
      if (world_get(w, wx, surf, wz) != BLK_GRASS) continue;
      Block p = surface_plant(w, wx, wz);
      if (p != BLK_AIR) chunk_put(c, w->height, lx, surf + 1, lz, p, &top);
    }
  }

  c->top = (int16_t)top;
  world_apply_edits(w, cx, cz);
  c->gen = 1;
  c->dirty = 1;
  w->gen_count++;
  return true;
}

bool world_chunk_ready(const World *w, int cx, int cz) {
  const Chunk *c = world_chunk(w, cx, cz);
  return c && c->gen;
}

bool world_neighbours_ready(const World *w, int cx, int cz) {
  for (int dz = -1; dz <= 1; ++dz)
    for (int dx = -1; dx <= 1; ++dx) {
      int nx = cx + dx, nz = cz + dz;
      if (!chunk_inb(w, nx, nz)) continue;
      const Chunk *c = &w->chunks[chunk_index(w, nx, nz)];
      if (!c->gen) return false;
    }
  return true;
}

/* ------------------------------------------------------------ voxel raycast */

static inline bool ray_hit_block(Block b) { return b != BLK_AIR; }

/* Slab test: does the segment [t0,t1] of the ray cross the box? On a hit,
 * writes the entry distance and the axis it entered on (-1 when the origin
 * is already inside the box, which keeps the zero normal of a cube hit). */
static bool ray_box_enter(vec3 o, vec3 d, float t0, float t1, const float b[6],
                          float *tenter, int *axis) {
  float oc[3] = {o.x, o.y, o.z};
  float dc[3] = {d.x, d.y, d.z};
  float lo = t0, hi = t1;
  int ax = -1;
  for (int i = 0; i < 3; ++i) {
    float b0 = b[i * 2], b1 = b[i * 2 + 1];
    if (fabsf(dc[i]) < 1e-9f) {
      if (oc[i] < b0 || oc[i] > b1) return false;
      continue;
    }
    float inv = 1.0f / dc[i];
    float ta = (b0 - oc[i]) * inv;
    float tb = (b1 - oc[i]) * inv;
    if (ta > tb) {
      float tmp = ta;
      ta = tb;
      tb = tmp;
    }
    if (ta > lo) {
      lo = ta;
      ax = i;
    }
    if (tb < hi) hi = tb;
    if (lo > hi) return false;
  }
  if (lo < t0) lo = t0;
  if (hi < t0 || lo > t1) return false;
  *tenter = lo;
  *axis = ax;
  return true;
}

Block world_raycast_target(const World *w, vec3 origin, vec3 dir, float max_dist, vec3 *hit,
                           vec3 *normal, int *bx, int *by, int *bz, int *nx, int *ny, int *nz,
                           bool ignore_water) {
  float len = v3len(dir);
  if (len < 1e-6f) return BLK_AIR;
  vec3 d = v3scale(dir, 1.0f / len);

  int ix = (int)floorf(origin.x), iy = (int)floorf(origin.y), iz = (int)floorf(origin.z);
  /* A delta this small cannot carry the ray across a whole face inside the reach,
     so the axis counts as flat. Read as a direction it makes the first step land
     on the voxel boundary the eye is already standing on and hop a block to the
     side, which is how a near-vertical look marked the neighbour column. */
  const float flat = 1e-6f;
  int sx = (d.x > flat) ? 1 : ((d.x < -flat) ? -1 : 0);
  int sy = (d.y > flat) ? 1 : ((d.y < -flat) ? -1 : 0);
  int sz = (d.z > flat) ? 1 : ((d.z < -flat) ? -1 : 0);

  /* How far along the ray, not along one axis, the first wall sits. These have
     to be divided by the axis delta exactly like the steps below; they used to
     be left as plain world distances, so a ray pointing almost straight down
     took its sideways step after half a block of fall and marked the neighbour
     in front of you instead of the block under the crosshair. */
  float tdx = (sx != 0) ? fabsf(1.0f / d.x) : 1e30f;
  float tdy = (sy != 0) ? fabsf(1.0f / d.y) : 1e30f;
  float tdz = (sz != 0) ? fabsf(1.0f / d.z) : 1e30f;
  float tmax_x = (sx == 0) ? 1e30f
                           : (sx > 0 ? (float)ix + 1.0f - origin.x : origin.x - (float)ix) * tdx;
  float tmax_y = (sy == 0) ? 1e30f
                           : (sy > 0 ? (float)iy + 1.0f - origin.y : origin.y - (float)iy) * tdy;
  float tmax_z = (sz == 0) ? 1e30f
                           : (sz > 0 ? (float)iz + 1.0f - origin.z : origin.z - (float)iz) * tdz;

  float t = 0.0f;
  int face = -1;
  for (int steps = 0; steps < 256; ++steps) {
    Block b = world_get(w, ix, iy, iz);
    if (ray_hit_block(b) && !(ignore_water && b == BLK_WATER)) {
      if (k_blocks[b].shape == SHAPE_FULL) {
        if (hit) {
          hit->x = origin.x + d.x * t;
          hit->y = origin.y + d.y * t;
          hit->z = origin.z + d.z * t;
        }
        vec3 n = v3(0, 0, 0);
        if (face == 0) n.x = (float)-sx;
        else if (face == 1) n.y = (float)-sy;
        else if (face == 2) n.z = (float)-sz;
        if (normal) *normal = n;
        if (bx) *bx = ix;
        if (by) *by = iy;
        if (bz) *bz = iz;
        if (nx) *nx = (int)(n.x);
        if (ny) *ny = (int)(n.y);
        if (nz) *nz = (int)(n.z);
        return b;
      }
      /* Non-cube shapes: the ray has to cross the drawn geometry, not just
       * the cell, so a rug is only targeted from above and a lantern only
       * where its body is. The boxes come from the mesher, so they always
       * match what was built for this cell. */
      float t_next = fminf(fminf(tmax_x, tmax_y), tmax_z);
      float bnds[SHAPE_BOUNDS_MAX][6];
      int nbox = world_shape_bounds(w, ix, iy, iz, b, bnds);
      for (int i = 0; i < nbox; ++i) {
        float wb[6];
        for (int k = 0; k < 6; ++k) wb[k] = bnds[i][k];
        wb[0] += (float)ix; wb[1] += (float)ix;
        wb[2] += (float)iy; wb[3] += (float)iy;
        wb[4] += (float)iz; wb[5] += (float)iz;
        float tent = 0.0f;
        int axis = -1;
        if (ray_box_enter(origin, d, t, t_next, wb, &tent, &axis)) {
          if (hit) {
            hit->x = origin.x + d.x * tent;
            hit->y = origin.y + d.y * tent;
            hit->z = origin.z + d.z * tent;
          }
          vec3 n = v3(0, 0, 0);
          if (axis == 0) n.x = (d.x > 0) ? -1.0f : 1.0f;
          else if (axis == 1) n.y = (d.y > 0) ? -1.0f : 1.0f;
          else if (axis == 2) n.z = (d.z > 0) ? -1.0f : 1.0f;
          if (normal) *normal = n;
          if (bx) *bx = ix;
          if (by) *by = iy;
          if (bz) *bz = iz;
          if (nx) *nx = (int)(n.x);
          if (ny) *ny = (int)(n.y);
          if (nz) *nz = (int)(n.z);
          return b;
        }
      }
      /* The ray passed through the cell without touching the shape: keep
       * marching instead of stopping on empty space. */
    }
    if (tmax_x < tmax_y && tmax_x < tmax_z) {
      t = tmax_x;
      ix += sx;
      tmax_x += tdx;
      face = 0;
    } else if (tmax_y < tmax_z) {
      t = tmax_y;
      iy += sy;
      tmax_y += tdy;
      face = 1;
    } else {
      t = tmax_z;
      iz += sz;
      tmax_z += tdz;
      face = 2;
    }
    if (t > max_dist) break;
    if (!world_inb(w, ix, iy, iz)) break;
  }
  return BLK_AIR;
}

bool world_raycast(const World *w, vec3 origin, vec3 dir, float max_dist, vec3 *hit, vec3 *normal,
                   Block *block, bool ignore_water) {
  Block b = world_raycast_target(w, origin, dir, max_dist, hit, normal, NULL, NULL, NULL, NULL, NULL,
                                 NULL, ignore_water);
  if (block) *block = b;
  return b != BLK_AIR;
}

void world_find_spawn(const World *w, float out[3]) {
  int cx = w->spec->sx / 2, cz = w->spec->sz / 2;
  float best_h = (float)w->water_y + 1.0f;
  int best_x = cx, best_z = cz, best_y = w->water_y + 2;
  for (int r = 0; r < 40 * 40; ++r) {
    int i = r % 21 - 10, j = r / 21 - 10;
    int x = fox_clampi(cx + i * 2, 4, w->spec->sx - 5);
    int z = fox_clampi(cz + j * 2, 4, w->spec->sz - 5);
    int y = world_surface_y(w, x, z);
    if (y > best_h) { best_h = (float)y; best_x = x; best_z = z; best_y = y; }
  }
  out[0] = (float)best_x + 0.5f;
  out[1] = (float)(best_y + 1);
  out[2] = (float)best_z + 0.5f;
}
