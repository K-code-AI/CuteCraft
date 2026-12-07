/* CuteCraft - tunables, world presets, and the remappable control table.
 *
 * Everything the R36S owner might want to change without rebuilding lives in
 * cutecraft.cfg next to the save file, so a wrong stick direction is a one-line
 * fix on the console rather than a recompile.
 */
#ifndef FOX_CFG_H
#define FOX_CFG_H

#include <stdbool.h>
#include <stdint.h>

#define GAME_NAME "CuteCraft"
#define FOX_VERSION "0.1.0"

#define CHUNK_XZ 16 /* chunks are CHUNK_XZ wide and deep; height follows the preset */

typedef enum {
  WP_SMALL = 0,
  WP_MEDIUM = 1,
  WP_LARGE = 2,
  WP_CUSTOM, /* whatever the player dialled in on the New World page */
  WP_COUNT
} WorldPreset;

typedef struct {
  const char *name;
  int sx, sy, sz; /* voxels */
  int view_dist;  /* metres before a chunk is culled */
  int water_y;    /* solid ground below this line gets flooded in low spots */
  float hill_amt, mountain_amt, tree_density;
} WorldSpec;

const WorldSpec *world_spec(WorldPreset p);
WorldPreset world_preset_by_name(const char *name, WorldPreset fallback);

/* WP_CUSTOM is a slot in the same table rather than a fourth size, so the whole
 * game keeps reading one const WorldSpec pointer and nothing outside cfg.c has to
 * know that four of its fields can move. The limits are what the world code
 * actually tolerates: sides are whole chunks, because a ragged edge column would
 * generate and mesh a partial chunk for nothing, and the tallest box stays close
 * to the large preset so the 1 GB device still has room left for meshes. */
#define CUSTOM_STEP 16 /* one chunk */
#define CUSTOM_SIDE_MIN 32
#define CUSTOM_SIDE_MAX 192
#define CUSTOM_HEIGHT_MIN 32
#define CUSTOM_HEIGHT_MAX 80

void world_spec_clamp_custom(int *sx, int *sy, int *sz);
void world_spec_set_custom(int sx, int sy, int sz);
void world_spec_custom(int *sx, int *sy, int *sz);

/* Discrete player actions. Analog stick axes are handled separately. */
typedef enum {
  ACT_JUMP = 0,
  ACT_SNEAK,
  ACT_BREAK,
  ACT_PLACE,
  ACT_FLY,
  ACT_VIEW,      /* toggle 1st / 3rd person */
  ACT_PREV,      /* hotbar */
  ACT_NEXT,
  ACT_MENU,      /* pause + save */
  ACT_HELP,
  ACT_QUIT,
  ACT_COUNT
} Action;

const char *action_name(Action a);
Action action_by_name(const char *name, Action fallback);

typedef struct {
  int btn;   /* SDL controller button index, -1 for none */
  int btn2;
  int key;   /* SDL keycode, 0 for none */
  int key2;
} Bind;

typedef struct {
  /* input feel */
  float look_sens_x, look_sens_y; /* radians per second at full stick */
  float deadzone_move, deadzone_look;
  bool invert_y, invert_x, swap_sticks;
  bool dpad_look;                 /* dpad also rotates the view (no analog stick) */

  /* camera */
  float fov_deg;
  float third_dist, third_height;

  /* world */
  WorldPreset preset;
  uint32_t seed;

  /* performance */
  int fps_cap;
  int render_scale_pct; /* 100 = native 640x480, 50 = half-res upscale */
  int view_dist;        /* 0 = use preset */

  /* presentation */
  bool day_night;
  float day_length_sec;
  bool sound;
  int volume_pct;
  int autosave_sec;
  bool show_fps;

  Bind binds[ACT_COUNT];
} Config;

extern Config cfg;

void cfg_defaults(Config *c);
bool cfg_load(Config *c, const char *path);   /* missing file is not an error */
bool cfg_write_template(const char *path);    /* documents every option */

/* Directory used for cutecraft.cfg, cutecraft.save and screenshots. */
const char *cfg_data_dir(void);
void cfg_set_data_dir(const char *dir);

#endif /* FOX_CFG_H */
