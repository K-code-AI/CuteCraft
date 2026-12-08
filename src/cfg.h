/* CuteCraft - tunables, world presets, and the remappable control table.
 *
 * Everything the R36S owner might want to change without rebuilding lives in
 * cutecraft.cfg next to the save file, so a wrong stick direction is a one-line
 * fix on the console rather than a recompile.
 */
#ifndef FOX_CFG_H
#define FOX_CFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GAME_NAME "CuteCraft"
#define FOX_VERSION "0.1.0"

#define CHUNK_XZ 16 /* chunks are CHUNK_XZ wide and deep; height follows the preset */

typedef enum {
  WP_SMALL = 0,
  WP_MEDIUM = 1,
  WP_LARGE = 2,
  WP_CUSTOM, /* whatever the player dialled in on the New World page */
  WP_EXPERIMENTAL, /* streams as far as the player walks; never holds it all */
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
 * generate and mesh a partial chunk for nothing. Height is no longer a choice:
 * every world is WORLD_HEIGHT tall, so the page only dials the footprint. */
#define WORLD_HEIGHT 80
#define CUSTOM_STEP 16 /* one chunk */
#define CUSTOM_SIDE_MIN 32
#define CUSTOM_SIDE_MAX 512

/* The experimental preset is not a box the machine holds all at once: it is a
 * 10000-by-10000 plane that streams columns in as the player walks and lets go
 * of the ones behind (see stream_update). The limit is what the save format's
 * 16-bit edit coordinates allow (32767) with room to spare, so a world this
 * wide still saves every edit the player makes anywhere on it. */
#define EXPERIMENTAL_SIDE 10000

void world_spec_clamp_custom(int *sx, int *sy, int *sz);
void world_spec_set_custom(int sx, int sy, int sz);
void world_spec_custom(int *sx, int *sy, int *sz);

/* How willing the herd is to run. Crouching is how you walk up to something and
 * look at it, so the middle row is the default: creep up crouched and the deer
 * lets you close, stand up and it remembers what you are. */
typedef enum {
  FLEE_ALWAYS = 0,
  FLEE_WHEN_RUNNING, /* a crouched player is not a threat */
  FLEE_NEVER,
  FLEE_COUNT
} FleePolicy;

const char *flee_name(FleePolicy p);   /* token written to cutecraft.cfg */
const char *flee_label(FleePolicy p);  /* words the Settings page shows */
FleePolicy flee_by_name(const char *name, FleePolicy fallback);

/* Herd size. ANIMAL_POOL is the array the creatures live in - the part that costs
 * memory and boxes per frame - so it is also the top of the range the Settings page
 * offers. Zero is a real choice: a world to build in with nothing wandering in it.
 * 50 slots is a few KB of state and a flat per-frame loop; the herd only updates
 * the ones that are active and near the player. */
#define ANIMAL_POOL 50
#define ANIMAL_LIMIT_MIN 0
#define ANIMAL_LIMIT_MAX ANIMAL_POOL
#define ANIMAL_LIMIT_DEFAULT 14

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
  ACT_INVENTORY, /* creative: the block library screen */
  ACT_PICK,    /* copy the aimed block into the held slot */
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
  bool sneak_hold;                /* 1: crouch while held; 0: one press toggles it */
  bool auto_jump;                 /* 1: walk up a full-block step; 0: it takes a jump */

  /* camera */
  float fov_deg;
  float third_dist, third_height;

  /* world */
  WorldPreset preset;
  uint32_t seed;
  int animal_limit;    /* live creatures kept near the player; 0 means an empty world */
  FleePolicy animals_flee;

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
bool cfg_save(const Config *c, const char *path); /* write live settings back out */

/* Names for the Settings page: the parser's lookup tables turned around, so
 * what is shown and written matches what is accepted. */
const char *button_name(int id);
void key_label(int sym, char *buf, size_t len);
void cfg_bind_label(const Bind *b, char *buf, size_t len);

/* Directory used for cutecraft.cfg, cutecraft.save and screenshots. */
const char *cfg_data_dir(void);
void cfg_set_data_dir(const char *dir);

#endif /* FOX_CFG_H */
