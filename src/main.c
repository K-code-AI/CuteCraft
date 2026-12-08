/* CuteCraft - entry point: options, main loop, frame pacing. */

#include "cfg.h"
#include "game.h"
#include "gl.h"
#include "input.h"
#include "save.h"
#include "util.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
  int width, height;
  bool fullscreen;
  bool headless;
  int frames;            /* 0 = run until quit */
  char shot[512];        /* capture at the final frame */
  uint32_t seed;
  bool seed_set;
  WorldPreset preset;
  bool preset_set;
  bool write_config;
  bool verbose;
  bool show_title;   /* force the title screen */
  bool cont;         /* jump straight into the saved game */
  bool test_save;    /* scripted save/load check, no input needed */
  bool test_stream;  /* scripted eviction check on the experimental world */
  bool test_fx;      /* scripted block break, to see the chips */
  bool test_quit;    /* open the exit confirm so headless shots can see it */
  bool test_menu;    /* open the NEW WORLD page so headless shots can see it */
  bool test_kb;      /* with --test-menu, open the name keyboard too */
  bool test_model;   /* open the form picker so headless shots can see it */
  bool test_settings; /* open the Settings page so headless shots can see it */
  bool test_settings_sub; /* Settings, already inside the keybinds sub menu */
  int test_settings_page;  /* open Settings inside group 1..5 for headless shots */
  bool test_sides;   /* NEW WORLD with the custom sides wound to the maximum */
  bool test_loadw;   /* open the LOAD WORLD page so headless shots can see it */
  bool test_inv;     /* open the inventory screen so headless shots can see it */
  bool test_animals; /* line every species up on a deck so headless shots can compare rigs */
  bool test_animals_close; /* --test-animals-close: same deck, camera at face height */
  int test_inv_tab;    /* --test-inv-tab N: open on category tab N */
  bool test_wood;         /* --test-wood: build the six-wood showcase near spawn */
  bool test_glass;        /* --test-glass: build the glass and pane showcase near spawn */
  bool test_veg;          /* --test-veg: build the vegetation showcase near spawn */
  bool test_mats;         /* --test-mats: build the material showcase near spawn */
  bool test_build;        /* --test-build: build the architecture showcase near spawn */
  bool test_swing;        /* --test-swing: also swing the demo gate and door open */
  bool test_deco;         /* --test-deco: build the lighting/decoration showcase */
  int test_stairs;      /* --test-stairs N: stair/slab/fence showcase, camera view N */
  int species;       /* --species N: start in that form, for shots and QA */
  bool third;        /* start in third person (useful for headless shots) */
  float cam_yaw, cam_pitch, cam_rise;
  bool cam_set;
  float px, py, pz;
  bool pos_set;
  float lx, ly, lz;
  bool look_set;
  float hour;         /* 0..24, sets the starting time of day */
  bool hour_set;
} Options;

static void usage(const char *argv0) {
  printf("Usage: %s [options]\n"
         "  --width N --height N   window size (default 640x480, the R36S panel)\n"
         "  --fullscreen           borderless fullscreen\n"
         "  --headless             EGL pbuffer, no window (automated checks)\n"
         "  --frames N             exit after N frames\n"
         "  --screenshot PATH      write a PPM of the last rendered frame\n"
         "  --world small|medium|large|custom|experimental\n"
         "  --seed N\n"
         "  --cam yaw,pitch,rise   override the starting view (degrees, blocks)\n"
         "  --pos x,y,z            start at an exact position (debug shots)\n"
         "  --look-at x,y,z        turn the camera toward a point\n"
         "  --hour H               start at this time of day, 0..24 (debug shots)\n"
         "  --third                start in third person\n"
         "  --savedir DIR          config, saves and screenshots (default: current directory)\n"
         "  --continue             skip the title and load the saved game\n"
         "  --show-title           force the title screen even with --world or --headless\n"
         "  --test-save            place and remove one block, save, reload, verify, exit\n"
         "  --test-stream          walk far on the experimental world: prove chunks are\n"
         "                         let go behind and the edit made before the walk survives\n"
         "  --test-fx              break a block under the crosshair, to shot the chips\n"
         "  --test-menu            open the NEW WORLD page (with --test-kb, the keyboard)\n"
         "  --test-model           open the form picker\n"
         "  --test-animals         line every species up near spawn for rig shots\n"
         "  --test-animals-close   same deck, camera down at face height\n"
         "  --test-settings        open the Settings page\n"
         "  --test-settings-sub    Settings, inside the keybinds sub menu\n"
         "  --test-settings-page N Settings, inside group N (1 input .. 5 time)\n"
         "  --test-sides           NEW WORLD custom sizes at the 512 clamp\n"
         "  --test-loadw           open the LOAD WORLD page\n"
         "  --test-inv             open the inventory screen (in a world)\n"
         "  --test-inv-tab N       inventory, on category tab N\n"
         "  --test-wood            build a six-wood showcase near spawn\n"
         "  --test-glass           build a glass and pane showcase near spawn\n"
         "  --test-veg             build a vegetation showcase near spawn\n"
         "  --test-mats            build a material showcase near spawn\n"
         "  --test-build          build an architecture showcase near spawn\n"
         "  --test-swing          open the demo gate and door with --test-build\n"
         "  --test-deco           build a lighting/decoration showcase near spawn\n"
         "  --test-stairs N       stair/slab/fence showcase, camera view 0..5\n"
         "  --species N            start in form N (0 rabbit, 1 chicken, 2 deer, 3 fox, 4 boar,\n"
         "                         5 wolf, 6 duck, 9 turtle, 10 panda, 11 axolotl, 12 tiger,\n"
         "                         13 white tiger)\n"
         "  --make-config          write a documented cutecraft.cfg and exit\n"
         "  --verbose\n",
         argv0);
}

static bool parse_args(int argc, char **argv, Options *o) {
  o->width = 640;
  o->height = 480;
  o->fullscreen = false;
  o->headless = false;
  o->third = false;
  o->frames = 0;
  o->shot[0] = '\0';
  o->seed = 0;
  o->seed_set = false;
  o->preset = WP_MEDIUM;
  o->preset_set = false;
  o->write_config = false;
  o->verbose = false;
  o->show_title = false;
  o->cont = false;
  o->cam_yaw = 0.0f;
  o->cam_pitch = 0.0f;
  o->cam_rise = 0.0f;
  o->cam_set = false;
  o->pos_set = false;
  o->look_set = false;
  o->species = -1;
  o->test_stairs = -1;

  for (int i = 1; i < argc; ++i) {
    const char *a = argv[i];
    const char *nxt = (i + 1 < argc) ? argv[i + 1] : NULL;
    if (!strcmp(a, "--width") && nxt) o->width = atoi(nxt), i++;
    else if (!strcmp(a, "--height") && nxt) o->height = atoi(nxt), i++;
    else if (!strcmp(a, "--fullscreen")) o->fullscreen = true;
    else if (!strcmp(a, "--headless")) o->headless = true;
    else if (!strcmp(a, "--frames") && nxt) o->frames = atoi(nxt), i++;
    else if (!strcmp(a, "--screenshot") && nxt) snprintf(o->shot, sizeof(o->shot), "%s", nxt), i++;
    else if (!strcmp(a, "--world") && nxt) o->preset = world_preset_by_name(nxt, WP_MEDIUM), o->preset_set = true, i++;
    else if (!strcmp(a, "--seed") && nxt) o->seed = (uint32_t)strtoul(nxt, NULL, 10), o->seed_set = true, i++;
    else if (!strcmp(a, "--savedir") && nxt) cfg_set_data_dir(nxt), i++;
    else if (!strcmp(a, "--cam") && nxt) {
      float y, p, r;
      if (sscanf(nxt, "%f,%f,%f", &y, &p, &r) == 3) {
        o->cam_yaw = y * 0.0174532924f;
        o->cam_pitch = p * 0.0174532924f;
        o->cam_rise = r;
        o->cam_set = true;
      }
      i++;
    } else if (!strcmp(a, "--third")) {
      o->third = true;
    } else if (!strcmp(a, "--pos") && nxt) {
      if (sscanf(nxt, "%f,%f,%f", &o->px, &o->py, &o->pz) == 3) o->pos_set = true;
      i++;
    } else if (!strcmp(a, "--look-at") && nxt) {
      if (sscanf(nxt, "%f,%f,%f", &o->lx, &o->ly, &o->lz) == 3) o->look_set = true;
      i++;
    } else if (!strcmp(a, "--hour") && nxt) {
      o->hour = (float)atof(nxt);
      o->hour_set = true;
      i++;
    } else if (!strcmp(a, "--make-config")) o->write_config = true;
    else if (!strcmp(a, "--verbose")) o->verbose = true;
    else if (!strcmp(a, "--show-title")) o->show_title = true;
    else if (!strcmp(a, "--continue")) o->cont = true;
    else if (!strcmp(a, "--test-save")) o->test_save = true;
    else if (!strcmp(a, "--test-stream")) o->test_stream = true;
    else if (!strcmp(a, "--test-fx")) o->test_fx = true;
    else if (!strcmp(a, "--test-quit")) o->test_quit = true;
    else if (!strcmp(a, "--test-menu")) o->test_menu = true;
    else if (!strcmp(a, "--test-kb")) o->test_kb = true;
    else if (!strcmp(a, "--test-model")) o->test_model = true;
    else if (!strcmp(a, "--test-animals")) o->test_animals = true;
    else if (!strcmp(a, "--test-animals-close")) o->test_animals_close = true;
    else if (!strcmp(a, "--test-settings")) o->test_settings = true;
    else if (!strcmp(a, "--test-settings-sub")) o->test_settings_sub = true;
    else if (!strcmp(a, "--test-settings-page") && nxt) o->test_settings_page = atoi(nxt), i++;
    else if (!strcmp(a, "--test-sides")) o->test_sides = true;
    else if (!strcmp(a, "--test-loadw")) o->test_loadw = true;
    else if (!strcmp(a, "--test-inv")) o->test_inv = true;
    else if (!strcmp(a, "--test-inv-tab") && nxt) o->test_inv_tab = atoi(nxt), i++;
    else if (!strcmp(a, "--test-wood")) o->test_wood = true;
    else if (!strcmp(a, "--test-glass")) o->test_glass = true;
    else if (!strcmp(a, "--test-veg")) o->test_veg = true;
    else if (!strcmp(a, "--test-mats")) o->test_mats = true;
    else if (!strcmp(a, "--test-build")) o->test_build = true;
    else if (!strcmp(a, "--test-swing")) o->test_swing = true;
    else if (!strcmp(a, "--test-deco")) o->test_deco = true;
    else if (!strcmp(a, "--test-stairs") && nxt) o->test_stairs = atoi(nxt), i++;
    else if (!strcmp(a, "--species") && nxt) o->species = atoi(nxt), i++;
    else if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(argv[0]); return false; }
    else { fprintf(stderr, "unknown option: %s\n", a); usage(argv[0]); return false; }
  }
  if (o->width < 160 || o->height < 120) { fprintf(stderr, "window too small\n"); return false; }
  return true;
}

/* The six-wood showcase: one column per wood - log, slab, stair, fence and a
   plank cap - on a stone platform, with the player parked in front of it. */
static void build_wood_demo(Game *g) {
  static const int woods[6][5] = {
      {BLK_LOG, BLK_PLANK, BLK_OAK_SLAB, BLK_OAK_STAIR, BLK_OAK_FENCE},
      {BLK_BIRCH_LOG, BLK_BIRCH_PLANK, BLK_BIRCH_SLAB, BLK_BIRCH_STAIR, BLK_BIRCH_FENCE},
      {BLK_SPRUCE_LOG, BLK_SPRUCE_PLANK, BLK_SPRUCE_SLAB, BLK_SPRUCE_STAIR, BLK_SPRUCE_FENCE},
      {BLK_JUNGLE_LOG, BLK_JUNGLE_PLANK, BLK_JUNGLE_SLAB, BLK_JUNGLE_STAIR, BLK_JUNGLE_FENCE},
      {BLK_ACACIA_LOG, BLK_ACACIA_PLANK, BLK_ACACIA_SLAB, BLK_ACACIA_STAIR, BLK_ACACIA_FENCE},
      {BLK_DARK_LOG, BLK_DARK_PLANK, BLK_DARK_SLAB, BLK_DARK_STAIR, BLK_DARK_FENCE},
  };
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  for (int i = 0; i < 6; ++i) {
    world_set(w, bx + i, gy + 1, bz, BLK_STONE);
    for (int k = 0; k < 5; ++k) world_set(w, bx + i, gy + 2 + k, bz, woods[i][k]);
  }
  g->player.pos = v3((float)bx + 2.5f, (float)gy + 3, (float)bz + 11);
  g->player.vel = v3(0, 0, 0);
  g->player.yaw = g->cam.yaw = 0;
  g->player.pitch = g->cam.pitch = -0.10f;
}

/* Glass showcase: a row of clear and stained blocks with a row of panes in
   front, so the blended sub-pass can be checked against the terrain. */
static void build_glass_demo(Game *g) {
  static const int show[10] = {BLK_GLASS, BLK_GLASS_WHITE, BLK_GLASS_BLACK, BLK_GLASS_RED,
                               BLK_GLASS_BLUE, BLK_GLASS_PANE, BLK_GLASS_WHITE_PANE,
                               BLK_GLASS_BLACK_PANE, BLK_GLASS_RED_PANE, BLK_GLASS_BLUE_PANE};
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  for (int i = 0; i < 10; ++i) world_set(w, bx + i, gy + 2, bz, show[i]);
  g->player.pos = v3((float)bx + 4.5f, (float)gy + 3, (float)bz + 8);
  g->player.vel = v3(0, 0, 0);
  g->player.yaw = g->cam.yaw = 0;
  g->player.pitch = g->cam.pitch = -0.08f;
}

static void build_mats_demo(Game *g) {
  static const int mats[10] = {BLK_SANDSTONE,   BLK_RED_SANDSTONE, BLK_TERRACOTTA,
                               BLK_MARBLE,      BLK_POLISHED_STONE, BLK_MOSSY_STONE,
                               BLK_MOSSY_BRICKS, BLK_CRACKED_BRICKS, BLK_SNOW,
                               BLK_CLAY};
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  for (int dz = 0; dz <= 4; ++dz)
    for (int dx = -1; dx <= 5; ++dx) world_set(w, bx + dx, gy + 1, bz + dz, BLK_STONE);
  for (int i = 0; i < 5; ++i) world_set(w, bx + i, gy + 2, bz + 1, mats[i]);
  for (int i = 0; i < 5; ++i) world_set(w, bx + i, gy + 2, bz + 3, mats[5 + i]);
  g->player.pos = v3((float)bx + 2, (float)gy + 5, (float)bz + 9);
  g->player.vel = v3(0, 0, 0);
  g->player.yaw = g->cam.yaw = 0;
  g->player.pitch = g->cam.pitch = -0.22f;
}


static int s_abx, s_aby, s_abz; /* where --test-build put the showcase */

static void build_arch_demo(Game *g) {
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  for (int dz = 0; dz <= 9; ++dz)
    for (int dx = -1; dx <= 11; ++dx) world_set(w, bx + dx, gy + 1, bz + dz, BLK_STONE);
  /* row A: slab, wall, pillar, column, slab */
  world_set(w, bx + 0, gy + 2, bz + 1, BLK_STONE_SLAB);
  world_set(w, bx + 1, gy + 2, bz + 1, BLK_STONE_WALL);
  world_set(w, bx + 2, gy + 2, bz + 1, BLK_PILLAR);
  world_set(w, bx + 3, gy + 2, bz + 1, BLK_COLUMN);
  world_set(w, bx + 4, gy + 2, bz + 1, BLK_STONE_SLAB);
  /* row B: three stone stairs rising toward a wall behind them, then column
   * and pillar and a longer wall run */
  for (int i = 0; i <= 2; ++i) {
    world_set(w, bx + i, gy + 2, bz + 3, BLK_STONE_STAIRS);
    world_set(w, bx + i, gy + 2, bz + 4, BLK_STONE);
  }
  world_set(w, bx + 4, gy + 2, bz + 3, BLK_COLUMN);
  world_set(w, bx + 5, gy + 2, bz + 3, BLK_PILLAR);
  world_set(w, bx + 6, gy + 2, bz + 3, BLK_STONE_WALL);
  world_set(w, bx + 7, gy + 2, bz + 3, BLK_STONE_WALL);
  /* row C: a closed door and a closed gate in their frames, and an open door */
  world_set(w, bx + 1, gy + 2, bz + 6, BLK_STONE_WALL);
  world_set(w, bx + 2, gy + 2, bz + 6, BLK_DOOR);
  world_set(w, bx + 2, gy + 3, bz + 6, BLK_DOOR);
  world_set(w, bx + 3, gy + 2, bz + 6, BLK_STONE_WALL);
  world_set(w, bx + 5, gy + 2, bz + 6, BLK_STONE_WALL);
  world_set(w, bx + 6, gy + 2, bz + 6, BLK_GATE);
  world_set(w, bx + 7, gy + 2, bz + 6, BLK_STONE_WALL);
  world_set(w, bx + 10, gy + 2, bz + 5, BLK_STONE_WALL);
  world_set(w, bx + 10, gy + 2, bz + 7, BLK_STONE_WALL);
  world_set(w, bx + 10, gy + 2, bz + 6, BLK_DOOR_OPEN);
  world_set(w, bx + 10, gy + 3, bz + 6, BLK_DOOR_OPEN);
  /* row D: the slab and stair combinations that used to leave see-through
   * holes where a half-high neighbour culled a whole face */
  world_set(w, bx + 0, gy + 2, bz + 8, BLK_STONE_SLAB);
  world_set(w, bx + 0, gy + 3, bz + 8, BLK_STONE_SLAB); /* stacked slabs */
  world_set(w, bx + 2, gy + 2, bz + 8, BLK_STONE_SLAB);
  world_set(w, bx + 2, gy + 3, bz + 8, BLK_STONE_STAIRS); /* stair over slab */
  world_set(w, bx + 4, gy + 2, bz + 8, BLK_STONE_STAIRS);
  world_set(w, bx + 5, gy + 2, bz + 8, BLK_STONE_SLAB); /* stair rising into slab */
  world_set(w, bx + 7, gy + 2, bz + 8, BLK_OAK_STAIR);
  world_set(w, bx + 7, gy + 2, bz + 9, BLK_OAK_STAIR); /* two-wide run */
  world_set(w, bx + 8, gy + 2, bz + 8, BLK_STONE);
  world_set(w, bx + 8, gy + 2, bz + 9, BLK_STONE); /* wall both rise into */
  world_set(w, bx + 9, gy + 2, bz + 8, BLK_STONE_SLAB);
  world_set(w, bx + 9, gy + 3, bz + 8, BLK_GLASS_PANE); /* pane over slab */
  s_abx = bx; s_aby = gy; s_abz = bz;
  g->player.pos = v3((float)bx + 5, (float)gy + 4.4f, (float)bz + 11);
  g->player.vel = v3(0, 0, 0);
  g->player.yaw = g->cam.yaw = 0;
  g->player.pitch = g->cam.pitch = -0.24f;
}

static void build_veg_demo(Game *g) {
  static const int plants[10] = {BLK_SHORT_GRASS, BLK_TALL_GRASS,  BLK_FERN,
                                 BLK_BUSH,         BLK_FLOWER_RED,  BLK_FLOWER_YELLOW,
                                 BLK_TALL_FLOWER,  BLK_MUSHROOM_RED, BLK_MUSHROOM_BROWN,
                                 BLK_SAPLING};
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  /* a flat stone deck so the showcase never hides behind terrain */
  for (int dz = 0; dz <= 4; ++dz)
    for (int dx = -1; dx <= 9; ++dx) world_set(w, bx + dx, gy + 1, bz + dz, BLK_STONE);
  for (int i = 0; i < 10; ++i) world_set(w, bx + i, gy + 2, bz + 1, plants[i]);
  world_set(w, bx + 1, gy + 2, bz + 3, BLK_OAK_LEAVES);
  world_set(w, bx + 2, gy + 2, bz + 3, BLK_BIRCH_LEAVES);
  world_set(w, bx + 3, gy + 2, bz + 3, BLK_FLOWER_POT);
  world_set(w, bx + 7, gy + 2, bz + 3, BLK_STONE);
  world_set(w, bx + 7, gy + 3, bz + 3, BLK_STONE);
  world_set(w, bx + 7, gy + 2, bz + 4, BLK_VINE);
  world_set(w, bx + 7, gy + 3, bz + 4, BLK_VINE);
  world_set(w, bx + 8, gy + 2, bz + 3, BLK_VINE);
  g->player.pos = v3((float)bx + 4.5f, (float)gy + 4, (float)bz + 9);
  g->player.vel = v3(0, 0, 0);
  g->player.yaw = g->cam.yaw = 0;
  g->player.pitch = g->cam.pitch = -0.12f;
}

/* Line every species up on a stone deck, frozen in place, so a headless shot can
 * compare all the rigs side by side. */
static void build_animals_demo(Game *g, bool close) {
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 2, bz = (int)g->player.pos.z - 14;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  for (int dz = -2; dz <= 8; ++dz)
    for (int dx = -3; dx <= 11; ++dx)
      for (int y = gy + 2; y <= gy + 6; ++y) world_set(w, bx + dx, y, bz + dz, BLK_AIR);
  for (int dz = 0; dz <= 6; ++dz)
    for (int dx = -2; dx <= 10; ++dx) world_set(w, bx + dx, gy + 1, bz + dz, BLK_STONE);
  static const Species row0[7] = {SPECIES_RABBIT, SPECIES_CHICKEN, SPECIES_DEER, SPECIES_FOX,
                                  SPECIES_BOAR,   SPECIES_WOLF,    SPECIES_PANDA};
  static const Species row1[7] = {SPECIES_DUCK, SPECIES_EAGLE, SPECIES_FISH, SPECIES_TURTLE,
                                  SPECIES_AXOLOTL, SPECIES_TIGER, SPECIES_WHITE_TIGER};
  Herd *h = &g->herd;
  for (int i = 0; i < ANIMAL_POOL; ++i) h->list[i].active = false;
  for (int i = 0; i < 14; ++i) {
    Animal *a = &h->list[i];
    int row = i / 7, k = i % 7;
    float x = (float)bx + 0.8f + (float)k * 1.3f + (row ? 0.65f : 0.0f);
    float z = (float)bz + 2.0f + (float)row * 2.0f;
    a->active = true;
    a->species = row ? row1[k] : row0[k];
    a->pos = a->prev = v3(x, (float)gy + 2, z);
    a->yaw = a->prev_yaw = a->heading = M_PI; /* face the camera */
    a->vy = 0;
    a->on_ground = true;
    a->phase = 0;
    a->speed = a->speed01 = 0;
    a->head_pitch = 0;
    a->state = ASTATE_IDLE;
    a->state_t = 999;
    /* hold a few head poses so one shot shows eyes at look-up and graze */
    if (i == 3) a->head_pitch = -0.7f; /* fox grazing */
    if (i == 5) a->head_pitch = 0.6f;  /* wolf looking up */
    if (i == 6) a->head_pitch = 1.0f;  /* panda looking well up */
    a->scale = 1.0f;
    a->fly_y = 0;
    a->salt = (uint32_t)i * 7919u;
  }
  if (close) {
    /* stand at the panda/tiger end, at face height, to judge eyes and occlusion */
    g->player.pos = v3((float)bx + 8.6f, (float)gy + 2.1f, (float)bz + 6.4f);
    g->player.vel = v3(0, 0, 0);
    g->player.yaw = g->cam.yaw = 0;
    g->player.pitch = g->cam.pitch = -0.08f;
  } else {
    g->player.pos = v3((float)bx + 5.0f, (float)gy + 3.5f, (float)bz + 10);
    g->player.vel = v3(0, 0, 0);
    g->player.yaw = g->cam.yaw = 0;
    g->player.pitch = g->cam.pitch = -0.22f;
  }
}

static void build_deco_demo(Game *g) {
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = (int)g->player.pos.y - 3;
  for (int dz = 0; dz <= 6; ++dz)
    for (int dx = -1; dx <= 6; ++dx) world_set(w, bx + dx, gy + 1, bz + dz, BLK_STONE);
  for (int dx = 0; dx <= 3; ++dx) world_set(w, bx + dx, gy + 2, bz + 1, BLK_STONE_WALL);
  world_set(w, bx + 1, gy + 2, bz + 2, BLK_PAINTING);
  world_set(w, bx + 0, gy + 2, bz + 3, BLK_TORCH);
  world_set(w, bx + 1, gy + 2, bz + 3, BLK_CANDLE);
  world_set(w, bx + 2, gy + 2, bz + 3, BLK_LANTERN);
  world_set(w, bx + 3, gy + 3, bz + 3, BLK_STONE);
  world_set(w, bx + 3, gy + 2, bz + 3, BLK_HANGING_LANTERN);
  world_set(w, bx + 4, gy + 2, bz + 3, BLK_STREET_LAMP);
  world_set(w, bx + 5, gy + 2, bz + 3, BLK_BOOKSHELF);
  world_set(w, bx + 5, gy + 3, bz + 3, BLK_BOOKSHELF);
  for (int dx = 0; dx <= 3; ++dx) world_set(w, bx + dx, gy + 2, bz + 4, BLK_CARPET);
  /* the dye wheel in cloth form: two rows of four behind the red one */
  static const Block k_demo_carpets[8] = {BLK_CARPET_WHITE,   BLK_CARPET_BLACK,
                                          BLK_CARPET_LGRAY,   BLK_CARPET_DGRAY,
                                          BLK_CARPET_YELLOW,  BLK_CARPET_BLUE,
                                          BLK_CARPET_ORANGE,  BLK_CARPET_GREEN};
  for (int i = 0; i < 8; ++i)
    world_set(w, bx + (i & 3), gy + 2, bz + 5 + (i >> 2), k_demo_carpets[i]);
  g->player.pos = v3((float)bx + 2, (float)gy + 3.4f, (float)bz + 8);
  g->player.vel = v3(0, 0, 0);
  g->player.yaw = g->cam.yaw = 0;
  g->player.pitch = g->cam.pitch = -0.22f;
}

/* The stair showcase: every rise orientation (free-standing, wall-hugging and
 * forced variants), a stacked stairway, stair+slab combos, and fences next to
 * slabs and stairs, on one deck. View N picks the camera so the same scene
 * can be shot from all four sides plus close range. */
static void build_stairs_demo(Game *g, int view) {
  World *w = &g->world;
  int bx = (int)g->player.pos.x + 4, bz = (int)g->player.pos.z;
  int gy = 0;
  for (int y = w->height - 1; y >= 0; --y)
    if (k_blocks[world_get(w, bx, y, bz)].solid) {
      gy = y;
      break;
    }
  for (int dz = -2; dz <= 11; ++dz)
    for (int dx = -2; dx <= 15; ++dx) world_set(w, bx + dx, gy + 1, bz + dz, BLK_STONE);
  /* row A: forced rise orientations, kept apart so neighbours cannot steer
   * the base stair: free (defaults to +X), then the -X, +Z and -Z variants */
  world_set(w, bx + 0, gy + 2, bz + 2, BLK_OAK_STAIR);
  world_set(w, bx + 2, gy + 2, bz + 2, BLK_OAK_STAIR_XM);
  world_set(w, bx + 4, gy + 2, bz + 2, BLK_OAK_STAIR_ZP);
  world_set(w, bx + 6, gy + 2, bz + 2, BLK_OAK_STAIR_ZM);
  world_set(w, bx + 8, gy + 2, bz + 2, BLK_STONE_STAIRS);
  world_set(w, bx + 10, gy + 2, bz + 2, BLK_STONE_STAIRS_XM);
  world_set(w, bx + 12, gy + 2, bz + 2, BLK_STONE_STAIRS_ZP);
  world_set(w, bx + 14, gy + 2, bz + 2, BLK_STONE_STAIRS_ZM);
  /* row B: base stairs deriving their rise from the wall behind them */
  for (int dy = 0; dy <= 1; ++dy) {
    world_set(w, bx + 1, gy + 2 + dy, bz + 6, BLK_STONE); /* wall at -X */
    world_set(w, bx + 5, gy + 2 + dy, bz + 6, BLK_STONE); /* wall at +X */
    world_set(w, bx + 9, gy + 2 + dy, bz + 5, BLK_STONE); /* wall at -Z */
    world_set(w, bx + 13, gy + 2 + dy, bz + 7, BLK_STONE); /* wall at +Z */
  }
  world_set(w, bx + 2, gy + 2, bz + 6, BLK_OAK_STAIR);    /* rises -X */
  world_set(w, bx + 4, gy + 2, bz + 6, BLK_OAK_STAIR);    /* rises +X */
  world_set(w, bx + 9, gy + 2, bz + 6, BLK_OAK_STAIR);    /* rises -Z */
  world_set(w, bx + 13, gy + 2, bz + 6, BLK_OAK_STAIR);   /* rises +Z */
  /* row C: a stairway stacked up along a wall, each step a base stair */
  for (int i = 0; i <= 2; ++i) {
    world_set(w, bx + 15, gy + 2 + i, bz + 6 - i, BLK_STONE);
    world_set(w, bx + 14, gy + 2 + i, bz + 6 - i, BLK_OAK_STAIR);
  }
  /* row D: stair and slab combinations that used to leak see-through holes */
  world_set(w, bx + 0, gy + 2, bz + 9, BLK_STONE_SLAB);
  world_set(w, bx + 0, gy + 3, bz + 9, BLK_STONE_SLAB); /* stacked slabs */
  world_set(w, bx + 2, gy + 2, bz + 9, BLK_STONE_STAIRS_ZP); /* rises into slab */
  world_set(w, bx + 2, gy + 2, bz + 10, BLK_STONE_SLAB);
  world_set(w, bx + 2, gy + 3, bz + 9, BLK_STONE_SLAB); /* slab over the rise */
  world_set(w, bx + 4, gy + 2, bz + 9, BLK_STONE_SLAB);
  world_set(w, bx + 5, gy + 2, bz + 9, BLK_OAK_STAIR_XM); /* slab beside a rise */
  world_set(w, bx + 6, gy + 2, bz + 9, BLK_STONE_STAIRS);
  world_set(w, bx + 6, gy + 3, bz + 9, BLK_STONE_SLAB); /* stair under slab */
  /* row E: fences hugging slabs and stairs, plus a connected run */
  world_set(w, bx + 9, gy + 2, bz + 9, BLK_STONE_SLAB);
  world_set(w, bx + 10, gy + 2, bz + 9, BLK_OAK_FENCE); /* fence beside slab */
  world_set(w, bx + 11, gy + 2, bz + 9, BLK_OAK_FENCE);
  world_set(w, bx + 12, gy + 2, bz + 9, BLK_OAK_FENCE);
  world_set(w, bx + 10, gy + 3, bz + 9, BLK_STONE_SLAB); /* slab under a fence */
  world_set(w, bx + 10, gy + 4, bz + 9, BLK_OAK_FENCE); /* fence over slab */
  world_set(w, bx + 14, gy + 2, bz + 9, BLK_OAK_STAIR_XM);
  world_set(w, bx + 13, gy + 2, bz + 9, BLK_OAK_FENCE); /* fence beside a rise */
  /* row G: every rise orientation boxed in by the neighbour kinds that
   * cull against partial shapes: slab on the rise side, fence on one
   * lateral side, full cells elsewhere */
  static const Block g_rise[4] = {BLK_OAK_STAIR, BLK_OAK_STAIR_XM,
                                  BLK_OAK_STAIR_ZP, BLK_OAK_STAIR_ZM};
  static const int g_dx[4] = {1, -1, 0, 0}, g_dz[4] = {0, 0, 1, -1};
  for (int r = 0; r < 4; ++r) {
    int sx = bx + 1 + r * 4, sz = bz + 0;
    world_set(w, sx, gy + 2, sz, g_rise[r]);
    for (int k = 0; k < 4; ++k) {
      Block filler = k == r           ? BLK_STONE_SLAB /* in the rise */
                     : k == (r + 1) % 4 ? BLK_OAK_FENCE
                     : BLK_STONE;                      /* full cell */
      world_set(w, sx + g_dx[k], gy + 2, sz + g_dz[k], filler);
    }
  }
  /* camera: four sides of the deck, a bird's eye, a close-up of row E,
   * and two close-ups of row G's boxed-in junctions */
  float cx = (float)bx + 7.0f, cy = (float)gy + 2.5f, cz = (float)bz + 6.0f;
  float px = cx, py = cy + 2.0f, pz = cz;
  switch (view) {
  case 0: px = cx; pz = cz + 10; break; /* from +Z looking -Z */
  case 1: px = cx; pz = cz - 10; break; /* from -Z looking +Z */
  case 2: px = cx + 12; pz = cz; break; /* from +X looking -X */
  case 3: px = cx - 12; pz = cz; break; /* from -X looking +X */
  case 4: px = cx + 4; py = cy + 9; pz = cz + 4; break; /* bird's eye */
  case 6: /* row G from the front, low enough to see the stair sides */
    px = (float)bx + 7.0f; py = (float)gy + 3.0f; pz = (float)bz + 5.0f;
    cx = (float)bx + 7.0f; cy = (float)gy + 2.4f; cz = (float)bz + 0.0f;
    break;
  case 7: /* the XM stair / fence junction of row G, seen from -Z */
    px = (float)bx + 5.0f; py = (float)gy + 3.0f; pz = (float)bz - 4.0f;
    cx = (float)bx + 5.5f; cy = (float)gy + 2.4f; cz = (float)bz + 0.0f;
    break;
  default: /* close range on the fence/slab/stair corner */
    px = (float)bx + 10.5f; py = (float)gy + 3.2f; pz = (float)bz + 13.5f;
    cx = (float)bx + 11.5f; cy = (float)gy + 2.6f; cz = (float)bz + 9.0f;
    break;
  }
  g->player.pos = v3(px, py, pz);
  g->player.vel = v3(0, 0, 0);
  vec3 d = v3sub(v3(cx, cy, cz), g->player.pos);
  float hl = sqrtf(d.x * d.x + d.z * d.z);
  g->player.yaw = g->cam.yaw = atan2f(-d.x, -d.z);
  g->player.pitch = g->cam.pitch = atan2f(d.y, hl);
}

int main(int argc, char **argv) {
  Options opt;
  if (!parse_args(argc, argv, &opt)) return opt.verbose ? 0 : 1;
  fox_log_set_verbose(opt.verbose);

  cfg_defaults(&cfg);
  char cfgpath[600];
  snprintf(cfgpath, sizeof(cfgpath), "%s/cutecraft.cfg", cfg_data_dir());
  if (opt.write_config) {
    bool ok = cfg_write_template(cfgpath);
    printf("%s %s\n", ok ? "wrote" : "failed to write", cfgpath);
    return ok ? 0 : 1;
  }
  cfg_load(&cfg, cfgpath);
  /* The streaming check only means anything on a world too big to hold:
   * --test-stream forces the experimental plane whatever was asked for. */
  if (opt.test_stream) {
    opt.preset = WP_EXPERIMENTAL;
    opt.preset_set = true;
  }
  if (opt.preset_set) cfg.preset = opt.preset;
  if (opt.seed_set) cfg.seed = opt.seed;

  fox_log("%s %s starting (world: %s, seed %u)", GAME_NAME, FOX_VERSION,
          world_spec(cfg.preset)->name, cfg.seed);

  if (!gl_init(opt.width, opt.height, GAME_NAME, opt.fullscreen, opt.headless)) {
    fprintf(stderr, "could not create an OpenGL ES 2.0 context\n");
    return 1;
  }
  gl_set_swap_interval(opt.headless ? 0 : 1);
  {
    GLint depth_bits = -1, stencil_bits = -1, r_bits = -1;
    glGetIntegerv(GL_DEPTH_BITS, &depth_bits);
    glGetIntegerv(GL_STENCIL_BITS, &stencil_bits);
    glGetIntegerv(GL_RED_BITS, &r_bits);
    fox_log("framebuffer: r=%d depth=%d stencil=%d glerr=%x", (int)r_bits, (int)depth_bits,
            (int)stencil_bits, (unsigned)glGetError());
  }

  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  glEnable(GL_CULL_FACE);
  glCullFace(GL_BACK);
  glViewport(0, 0, glc.width, glc.height);

  Game game;
  if (!game_init(&game, cfg.preset, cfg.seed)) {
    gl_shutdown();
    return 1;
  }
  game.screen_w = glc.width;
  game.screen_h = glc.height;
  if (opt.species >= 0 && opt.species < SPECIES_COUNT) {
    if (species_playable((Species)opt.species))
      game.player_species = (Species)opt.species;
    else
      fox_log("--species %s is not a playable form; keeping the default",
              species_name((Species)opt.species));
  }

  input_init();

  /* Boot order: --continue loads the save straight away, otherwise the title
   * screen unless a world was asked for on the command line. The camera
   * override only makes sense once a world is actually loaded. */
  bool to_title = !opt.cont && !opt.preset_set && !opt.headless;
  if (opt.show_title) to_title = true;

  if (!to_title) {
    if (opt.cont) {
      char path[SAVE_PATH_MAX];
      char msg[96];
      msg[0] = '\0';
      if (save_last_path(path, sizeof(path))) {
        SaveGame *sg = save_read_path(path, msg, sizeof(msg));
        if (!sg) {
          fox_log("no save to continue: %s", msg);
        } else {
          WorldPreset preset;
          uint32_t seed;
          int sx, sz;
          save_meta(sg, &preset, &seed, &sx, &sz);
          cfg.preset = preset;
          cfg.seed = seed;
          /* Rebuild a custom world at the footprint it was saved with. */
          if (preset == WP_CUSTOM) world_spec_set_custom(sx, WORLD_HEIGHT, sz);
          game_free(&game);
          if (!game_init(&game, preset, seed)) {
            input_shutdown();
            gl_shutdown();
            return 1;
          }
          game.screen_w = glc.width;
          game.screen_h = glc.height;
          if (opt.species >= 0 && opt.species < SPECIES_COUNT &&
              species_playable((Species)opt.species))
            game.player_species = (Species)opt.species;
          /* The log must be complete before game_enter_world generates chunks. */
          world_edits_suppress(&game.world, true);
          save_apply(&game, sg);
          world_edits_suppress(&game.world, false);
          save_release(sg);
        }
      } else {
        fox_log("no save to continue: none in %s", cfg_data_dir());
      }
    }
    game_enter_world(&game);
  } else {
    game_show_title(&game);
    if (opt.seed_set) game.nw.seed_locked = true; /* typed seed: shown, not stepped */
  }

  if (opt.cam_set || (opt.headless && !to_title)) {
    if (!opt.cam_set) {
      opt.cam_yaw = 0.85f;
      opt.cam_pitch = -0.16f;
      opt.cam_rise = 7.0f;
    }
    game.player.pos.y += opt.cam_rise;
    game.player.vel = v3(0, 0, 0);
    game.player.yaw = opt.cam_yaw;
    game.player.pitch = opt.cam_pitch;
    game.player.flying = true;
  }

  /* --pos x,y,z drops the camera at an exact spot; --look-at x,y,z turns it
     toward a point instead. Both exist so a headless shot can frame anything
     worth checking (a pond, a cave) without walking there by hand. */
  if (opt.pos_set) {
    game.player.pos = v3(opt.px, opt.py, opt.pz);
    game.player.vel = v3(0, 0, 0);
    game.player.flying = true;
  }
  if (opt.look_set) {
    vec3 d = v3sub(v3(opt.lx, opt.ly, opt.lz), game.player.pos);
    float hl = sqrtf(d.x * d.x + d.z * d.z);
    game.player.yaw = atan2f(-d.x, -d.z);
    game.player.pitch = atan2f(d.y, hl);
  }
  if (opt.hour_set) game.time_of_day = fox_clampf(opt.hour / 24.0f, 0.0f, 0.999f);

  /* --third lets a headless shot show how the model sits in frame. */
  game.player.third_person = opt.third;

  if (!opt.headless && !input_has_controller() && game.state == FOX_PLAY)
    input_set_mouse_capture(true);

  const float step = 1.0f / 60.0f;
  double acc = 0.0;
  /* Button edges belong to the simulation, and a rendered frame faster than the
   * fixed step runs no sim step at all - edges pumped on such a frame used to
   * die here, so a single press sometimes never reached the game and settings
   * needed several presses. Carry them to the next frame instead. */
  Intent carry;
  memset(&carry, 0, sizeof(carry));
  carry.hotbar_pick = -1;
  Uint32 start = SDL_GetTicks();
  Uint32 cap_due = 0;   /* next frame's deadline, for the fps cap */
  bool cap_synced = false;
  Uint64 t_last = SDL_GetPerformanceCounter();
  int frame = 0;
  float fps_acc = 0.0f;
  int fps_n = 0;
  long draws_acc = 0; /* draw calls summed over frames, reported with --verbose */
  bool running = true;

  /* Scripted check for the delta log, driven by --test-save: no keyboard or pad
   * involved. Place a cobblestone high in the air (no terrain up there) and save,
   * undo it so the entry drops out of the log, then reload from disk into a world
   * that has been torn down and rebuilt so only what reached the file can come
   * back. t_timer counts sim steps since the last phase change. */
  int t_phase = 0;
  int t_timer = 0;

  while (running) {
    Uint64 now = SDL_GetPerformanceCounter();
    float dt = (float)((double)(now - t_last) / (double)SDL_GetPerformanceFrequency());
    t_last = now;
    if (dt > 0.25f) dt = 0.25f;
    if (opt.headless && dt < 1.0f / 60.0f) dt = 1.0f / 60.0f; /* headless frames cost no
                                                     * vsync wait, so keep the sim clock
                                                     * moving or nothing ever animates */
    if (dt <= 0.0f) dt = 0.001f;

    input_new_frame(dt);
    Intent in;
    memset(&in, 0, sizeof(in));
    in.hotbar_pick = -1;
    if (!input_pump(&in)) running = false;
    if (in.quit) {
      /* closing the window is an exit: save the world first, like the pause
       * menu's QUIT does */
      if (game.state == FOX_PLAY || game.state == FOX_PAUSE) {
        char m[96];
        save_write(&game, m, sizeof(m));
      }
      running = false;
    }

    acc += dt;
    int steps = 0;
    /* Edges carried from a frame that ran no sim step are still live. */
    for (int i = 0; i < ACT_COUNT; ++i) in.press[i] = in.press[i] || carry.press[i];
    in.nav_up |= carry.nav_up;
    in.nav_down |= carry.nav_down;
    in.nav_left |= carry.nav_left;
    in.nav_right |= carry.nav_right;
    in.trig_l_press = in.trig_l_press || carry.trig_l_press;
    in.trig_r_press = in.trig_r_press || carry.trig_r_press;
    if (carry.raw_key_hit) {
      in.raw_key = carry.raw_key;
      in.raw_key_hit = true;
    }
    if (carry.raw_btn_hit) {
      in.raw_btn = carry.raw_btn;
      in.raw_btn_hit = true;
    }
    if (in.hotbar_pick == -1) in.hotbar_pick = carry.hotbar_pick;
    memset(&carry, 0, sizeof(carry));
    carry.hotbar_pick = -1;
    while (acc >= (double)step && steps < 4) {
      game_frame(&game, &in, step);
      acc -= step;
      steps++;
      /* Edges belong to one step: a slow frame runs several steps, and the
       * settings page and the inventory tabs must see each press once, not
       * flip a toggle back and forth or skip whole tabs in one frame. */
      memset(in.press, 0, sizeof(in.press));
      in.nav_up = in.nav_down = in.nav_left = in.nav_right = false;
      in.trig_l_press = in.trig_r_press = false;
      in.raw_key_hit = false;
      in.raw_btn_hit = false;
      in.hotbar_pick = -1;
    }
    if (steps == 0) {
      /* This frame ran no sim: keep the edges alive for the next one. */
      carry = in;
      carry.quit = false;
    }

    /* Scripted check for the delta log: place a block and save, undo it and see
     * the entry drop out, then put it back and reload from disk into a world
     * that has been torn down and rebuilt - so only what really reached the
     * file can reappear. */
    if (opt.test_save && game.state == FOX_PLAY) {
      static int tx, ty, tz; /* the test voxel, fixed for all phases */
      bool quit_now = false;
      char m[96];
      ++t_timer;
      if (t_phase == 0 && t_timer < 120) {
        /* let streaming settle first */
      } else if (t_phase == 0) {
        tx = (int)game.player.pos.x;
        ty = fox_clampi((int)game.player.pos.y + 12, 2, world_spec(cfg.preset)->sy - 3);
        tz = (int)game.player.pos.z;
        if (!world_chunk(&game.world, tx / CHUNK_XZ, tz / CHUNK_XZ)->gen) { /* wait */ }
        else {
          world_set(&game.world, tx, ty, tz, BLK_COBBLE);
          if (!save_write(&game, m, sizeof(m))) fox_log("TEST FAIL save: %s", m);
          else fox_log("TEST set cobble at %d %d %d, log has %d edits", tx, ty, tz,
                       world_delta_count(&game.world));
          t_phase = 1;
          t_timer = 0;
        }
      } else if (t_phase == 1) { /* one frame after the first save */
        world_set(&game.world, tx, ty, tz, BLK_AIR); /* back to generated -> dropped */
        if (!save_write(&game, m, sizeof(m))) fox_log("TEST FAIL resave: %s", m);
        else fox_log("TEST after undo the log holds %d edits", world_delta_count(&game.world));
        t_phase = 2;
        t_timer = 0;
      } else if (t_phase == 2) {
        world_set(&game.world, tx, ty, tz, BLK_COBBLE); /* one edit that must survive */
        if (!save_write(&game, m, sizeof(m))) fox_log("TEST FAIL save 3: %s", m);
        else fox_log("TEST re-placed cobble, saved %d edits", world_delta_count(&game.world));
        char path[SAVE_PATH_MAX];
        SaveGame *sg = save_last_path(path, sizeof(path)) ? save_read_path(path, m, sizeof(m))
                                                          : NULL;
        if (!sg) fox_log("TEST FAIL load: %s", m);
        else {
          WorldPreset wp;
          uint32_t ws;
          int wx, wz;
          save_meta(sg, &wp, &ws, &wx, &wz);
          game_free(&game);
          if (!game_init(&game, wp, ws)) fox_log("TEST FAIL re-init");
          else {
            game.screen_w = glc.width;
            game.screen_h = glc.height;
            world_edits_suppress(&game.world, true);
            save_apply(&game, sg);
            world_edits_suppress(&game.world, false);
            game.state = FOX_PLAY; /* streaming resumes from here */
            fox_log("TEST fresh world loaded %d edits from disk", world_delta_count(&game.world));
            t_phase = 3;
            t_timer = 0;
          }
          save_release(sg);
        }
      } else if (t_phase == 3 && t_timer >= 180) {
        {
        /* chunks regenerate lazily around the player; by now the test voxel's
         * chunk has been generated from raw terrain plus the loaded log */
        Chunk *tc = world_chunk(&game.world, tx / CHUNK_XZ, tz / CHUNK_XZ);
        Block got = world_get(&game.world, tx, ty, tz);
        fox_log("TEST verify chunk gen=%d delta_count=%d voxel=%d", tc ? (int)tc->gen : -1,
                world_delta_count(&game.world), (int)got);
        fox_log("TEST block after reload = %s", got == BLK_COBBLE ? "COBBLE" : "NOT COBBLE");
        fox_log(got == BLK_COBBLE ? "TEST PASS round trip" : "TEST FAIL expected COBBLE");
        quit_now = true;
        }
      }
      if (quit_now) running = false;
    }

    /* Scripted check for the streaming world: the experimental plane cannot
     * hold every column at once, so make one edit at home, fly far away until
     * the eviction sweep lets the home chunks go, then come back and prove the
     * chunk rebuilt itself from the seed with the edit still in it. */
    if (opt.test_stream && game.state == FOX_PLAY) {
      static int st_phase = 0, st_wait = 0;
      static vec3 st_home;
      static int st_vx, st_vy, st_vz; /* the test voxel, fixed for all phases */
      bool quit_now = false;
      ++st_wait;
      if (st_phase == 0 && st_wait < 120) {
        /* let streaming settle around spawn first */
      } else if (st_phase == 0) {
        int pcx = (int)game.player.pos.x / CHUNK_XZ;
        int pcz = (int)game.player.pos.z / CHUNK_XZ;
        Chunk *c = world_chunk(&game.world, pcx, pcz);
        if (!c || !c->gen) { /* wait for the spawn chunk */ }
        else {
          st_vx = (int)game.player.pos.x;
          st_vy = fox_clampi((int)game.player.pos.y + 2, 2, world_spec(cfg.preset)->sy - 3);
          st_vz = (int)game.player.pos.z;
          world_set(&game.world, st_vx, st_vy, st_vz, BLK_COBBLE);
          st_home = game.player.pos;
          fox_log("TEST stream: cobble at %d %d %d, log has %d edit(s)", st_vx, st_vy, st_vz,
                  world_delta_count(&game.world));
          /* fly 200 chunks away: no gravity, so the trip cannot fall anywhere */
          game.player.flying = true;
          game.player.pos = v3(st_home.x + 200.0f * CHUNK_XZ, 70.0f, st_home.z);
          game.player.vel = v3(0.0f, 0.0f, 0.0f);
          st_phase = 1;
          st_wait = 0;
        }
      } else if (st_phase == 1) {
        /* the far ground must appear while the home ground is let go */
        int hcx = (int)st_home.x / CHUNK_XZ, hcz = (int)st_home.z / CHUNK_XZ;
        Chunk *hc = world_chunk(&game.world, hcx, hcz);
        int fcx = (int)game.player.pos.x / CHUNK_XZ, fcz = (int)game.player.pos.z / CHUNK_XZ;
        Chunk *fc = world_chunk(&game.world, fcx, fcz);
        bool gone = hc && !hc->gen && !hc->v;
        if (gone && fc && fc->gen) {
          fox_log("TEST stream: home chunk let go after %d frames, far chunk generated",
                  st_wait);
          game.player.pos = st_home;
          game.player.vel = v3(0.0f, 0.0f, 0.0f);
          game.player.flying = false;
          st_phase = 2;
          st_wait = 0;
        } else if (st_wait > 1200) {
          fox_log("TEST FAIL stream: eviction never happened (home gen=%d v=%p, far gen=%d)",
                  hc ? (int)hc->gen : -1, hc ? (void *)hc->v : NULL, fc ? (int)fc->gen : -1);
          quit_now = true;
        }
      } else if (st_phase == 2) {
        int hcx = (int)st_home.x / CHUNK_XZ, hcz = (int)st_home.z / CHUNK_XZ;
        Chunk *hc = world_chunk(&game.world, hcx, hcz);
        if (hc && hc->gen) {
          Block got = world_get(&game.world, st_vx, st_vy, st_vz);
          int n = world_delta_count(&game.world);
          fox_log("TEST stream: home chunk rebuilt, voxel = %s, log holds %d edit(s)",
                  got == BLK_COBBLE ? "COBBLE" : "NOT COBBLE", n);
          fox_log(got == BLK_COBBLE && n == 1 ? "TEST PASS stream round trip"
                                              : "TEST FAIL expected the cobble to survive");
          quit_now = true;
        } else if (st_wait > 1200) {
          fox_log("TEST FAIL stream: home chunk never came back");
          quit_now = true;
        }
      }
      if (quit_now) running = false;
    }

    /* --test-fx pulls a block out from under the crosshair every few frames so
     * a headless shot catches the chips mid-flight. It drives the same path a
     * controller button takes, from here instead of the pad. */
    if (opt.test_fx && game.state == FOX_PLAY && (frame % 10) == 0) game_script_break(&game);
    if (opt.test_quit && frame == 10 && game.state == FOX_PLAY) game_script_quit_confirm(&game);
    if (opt.test_menu && frame == 2 && game.state == FOX_TITLE)
      game_script_menu(&game, "FOX HOLLOW", opt.test_kb);
    if (opt.test_model && frame == 2 && game.state == FOX_TITLE) game_script_model(&game);
    if (opt.test_settings && frame == 2 && game.state == FOX_TITLE) game_script_settings(&game);
    if (opt.test_settings_sub && frame == 2 && game.state == FOX_TITLE)
      game_script_settings_sub(&game);
    if (opt.test_settings_page > 0 && frame == 2 && game.state == FOX_TITLE)
      game_script_settings_page(&game, opt.test_settings_page);
    if (opt.test_sides && frame == 2 && game.state == FOX_TITLE) game_script_nw_sides_max(&game);
    if (opt.test_loadw && frame == 2 && game.state == FOX_TITLE) game_script_loadw(&game);
    if (opt.test_inv && frame == 2 && game.state == FOX_PLAY) {
      game_script_inv(&game);
      if (opt.test_inv_tab > 0) game.inv_tab = fox_clampi(opt.test_inv_tab, 0, CAT_COUNT);
    }
    if (opt.test_wood && frame == 2 && game.state == FOX_PLAY) build_wood_demo(&game);
    if (opt.test_glass && frame == 2 && game.state == FOX_PLAY) build_glass_demo(&game);
    if (opt.test_veg && frame == 2 && game.state == FOX_PLAY) build_veg_demo(&game);
    if ((opt.test_animals || opt.test_animals_close) && frame == 2 && game.state == FOX_PLAY)
      build_animals_demo(&game, opt.test_animals_close);
    if (opt.test_mats && frame == 2 && game.state == FOX_PLAY) build_mats_demo(&game);
    if (opt.test_build && frame == 2 && game.state == FOX_PLAY) build_arch_demo(&game);
    if (opt.test_deco && frame == 2 && game.state == FOX_PLAY) build_deco_demo(&game);
    if (opt.test_stairs >= 0 && frame == 2 && game.state == FOX_PLAY)
      build_stairs_demo(&game, opt.test_stairs);


    if (opt.test_swing && frame == 3 && game.state == FOX_PLAY) {
      swing_at(&game, s_abx + 6, s_aby + 2, s_abz + 6);
      swing_at(&game, s_abx + 2, s_aby + 2, s_abz + 6);
    }

    if (game.want_quit) running = false;

    /* how far into the next step the render sits, for creature smoothing */
    game.sim_alpha = fox_clampf((float)(acc / (double)step), 0.0f, 1.0f);

    game_draw(&game);

    draws_acc += game.draws_last_frame;
    fps_acc += dt;
    fps_n++;
    if (fps_acc >= 0.5f) {
      game.fps = (int)((float)fps_n / fps_acc + 0.5f);
      fps_acc = 0.0f;
      fps_n = 0;
    }

    /* capture the frame we just drew, while it is still the read buffer */
    if (opt.shot[0] && opt.frames > 0 && frame + 1 >= opt.frames && !gl_save_ppm(opt.shot))
      fprintf(stderr, "screenshot failed\n");

    gl_present();
    frame++;
    if (opt.frames > 0 && frame >= opt.frames) running = false;

    if (!opt.headless && cfg.fps_cap > 0) {
      /* Pace against a moving deadline, not frame * period: the cap can change
       * mid-run on the Settings page, and the old formula then owed every frame
       * already drawn the new, longer period - an ever-growing sleep that froze
       * the game the moment the cap was lowered. Re-sync when behind so a cap
       * change only paces the frames from now on. */
      Uint32 per = (Uint32)(1000.0 / (double)cfg.fps_cap);
      Uint32 tick = SDL_GetTicks();
      if (!cap_synced || tick >= cap_due) {
        cap_due = tick + per; /* first frame, behind, or cap just changed */
      } else {
        SDL_Delay(cap_due - tick);
        cap_due = SDL_GetTicks() + per;
      }
      cap_synced = true;
    }
  }

  double secs = (double)(SDL_GetTicks() - start) / 1000.0;
  if (secs > 0.0) fox_log("%d frames in %.2fs = %.1f fps", frame, secs, (double)frame / secs);
  if (fox_log_verbose()) fox_log("draw calls per frame: %d", draws_acc / fox_maxi(frame, 1));

  /* A clean exit saves the world that is actually loaded; a --frames run is an
   * automated check and must not overwrite a player's save. */
  if (!opt.frames && game.state == FOX_PLAY) {
    char msg[96];
    if (save_write(&game, msg, sizeof(msg))) fox_log("auto-save: %s", msg);
    else fox_log("auto-save failed: %s", msg);
  }

  input_shutdown();
  game_free(&game);
  gl_shutdown();
  return 0;
}
