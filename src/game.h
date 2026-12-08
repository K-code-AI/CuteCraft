/* CuteCraft - the game loop glue: streaming, interaction, time of day. */
#ifndef FOX_GAME_H
#define FOX_GAME_H

#include "animals.h"
#include "hud.h"
#include "particles.h"
#include "player.h"
#include "renderer.h"
#include "sound.h"
#include "world.h"

typedef enum {
  FOX_LOAD = 0,
  FOX_TITLE,
  FOX_NEWWORLD,
  FOX_MODEL,
  FOX_PLAY,
  FOX_PAUSE,
  FOX_SETTINGS,
  FOX_LOADW,
  FOX_INVENTORY /* creative: the block library over a frozen world */
} GameState;

/* Menu rows: one selectable line in the title or pause menu. */
typedef struct {
  const char *label;
  bool enabled;
} MenuItem;

#define MENU_MAX_ITEMS 8

/* Longest whole save-file path. save.c builds "<saves dir>/<name>"; the dir
 * is kept under 600 bytes and a dirent name is at most NAME_MAX (255), so a
 * join is at most 599 + 1 + 255 + NUL = 856 bytes. Every buffer holding a
 * full path is this size so those joins cannot truncate. */
#define SAVE_PATH_MAX 896

typedef struct {
  MenuItem item[MENU_MAX_ITEMS];
  int n_items;
  int sel;
} Menu;

/* A world being configured on the NEW WORLD screen. */
typedef struct {
  WorldPreset preset;
  uint32_t seed;
  bool seed_locked; /* typed with --seed: shown but not editable */
  char name[24];    /* world name, saved with the save file */
  int csx;          /* custom footprint while WP_CUSTOM is on the page */
  int row;          /* cursor over NAME / SIZE / [SIDES] / SEED / CREATE */
} NewWorldUI;

/* Virtual keyboard state. The NEW WORLD name field rides on it, so the
 * keyboard lives in exactly one place. */
typedef struct {
  char text[24]; /* same bound as the world name it types into */
  int r, c;
  bool open;
} Kb;

/* One cursor timer pair per direction role: the direction being held (0 when
 * idle), how long it has been held and when it last repeated. Every menu walks
 * through repeat_step() so tap-to-step and hold-to-scroll feel the same on all
 * of them, and so a pad reporting dpad and stick at once cannot skip a row. */
typedef struct {
  int dir;
  float hold_t;
  float rep_t;
} Repeat;

typedef struct {
  World world;
  Renderer rend;
  GLuint tex_atlas, tex_font;
  Hud hud;
  Player player;
  Herd herd;
  Particles fx; /* block chips and footstep dust, drawn in the creatures' batch */
  Sound snd;    /* procedural effects; inert when the device has no audio */
  bool was_ground;  /* edge detector for the landing thud */
  float fall_speed; /* downward speed at the moment before a landing */
  float step_phase; /* last walk_phase, so footfalls can be counted */
  float step_acc;
  Sky sky;
  GameState state;
  Menu menu;
  NewWorldUI nw;
  /* The form chosen on the picker. Session only: never written to the save,
     and every form keeps the same camera and eye height. */
  Species player_species;
  bool model_then_new; /* picker confirm starts a new world, not a continue */
  char load_pick[SAVE_PATH_MAX]; /* save file the picker will load; empty = newest save */
  int model_sel;       /* cursor over the species list */
  /* Shared cursor timers: rep_v walks row lists, rep_h dials values and turns
     the carousel. Tap steps once, holding keeps going after a short delay. */
  Repeat rep_v, rep_h;
  char world_name[24]; /* shown on the title, saved in the save file */
  bool help_open; /* overlay on top of pause or play */
  bool confirm_exit;   /* pause menu asks: back to the title, or out of the game */
  int confirm_sel;
  float autosave_t;    /* seconds of play since the last autosave */

  float time_of_day; /* 0..1 */
  double elapsed;
  float sim_alpha; /* how far this render is into the last sim step */
  int screen_w, screen_h;
  Camera cam; /* last camera built, so picking and drawing share one ray */

  int fps;
  float fps_acc;
  int fps_frames;
  int draws_last_frame;
  int tris_last_frame;

  /* Where the chunk-eviction sweep currently is in the linear chunk grid. A
   * cursor, not a scan: a full pass would cost one visit per chunk every
   * frame, which on the experimental plane is 390k visits. */
  int evict_at;

  /* Settings page: which page is open (PG_MAIN or a group), the cursor row on
   * it, the action whose button is being captured (-1 when idle). set_return
   * remembers whether the page was opened from the title or from the pause. */
  int set_page;
  int set_row;
  int set_capture;
  bool set_sub;       /* true while the keybind sub menu is open */
  GameState set_return;

  /* Inventory screen cursor: row over the tabs, block grid and hotbar row;
     the hotbar slot staged as the source of a swap (-1 when none is staged);
     the category tab (0 = ALL). */
  int inv_row, inv_col, inv_top, inv_pick, inv_tab;
  Kb nw_kb;

  char status[96];
  float status_time;
  bool want_quit;
} Game;

bool game_init(Game *g, WorldPreset preset, uint32_t seed);
void game_free(Game *g);
/* Build the title screen. world_init/renderer_init must have run already; the
 * terrain is not streamed until a world is chosen, so boot stays cheap. */
void game_show_title(Game *g);
/* Bring up an existing Game directly (--world / --headless). */
bool game_enter_world(Game *g);
/* One simulation step plus a frame. dt is clamped by the caller. */
void game_frame(Game *g, const Intent *in, float dt);
void game_draw(Game *g);
/* Break whatever the crosshair is on, through the ordinary interaction path.
 * Only --test-fx uses it: it exists so the debris can be screenshotted headless
 * instead of adding a second, pretend implementation of a block break. */
void swing_at(Game *g, int tx, int ty, int tz);
void game_script_break(Game *g);
/* Open the pause menu's exit question; only --test-quit uses it. */
void game_script_quit_confirm(Game *g);
void game_script_menu(Game *g, const char *name, bool kb);
void game_script_model(Game *g);
/* Open the Settings page; only --test-settings uses it. */
void game_script_settings(Game *g);
void game_script_settings_sub(Game *g);
void game_script_settings_page(Game *g, int page);
void game_script_loadw(Game *g);
void game_script_inv(Game *g); /* open the inventory screen for headless shots */
void game_script_nw_sides_max(Game *g);

#endif /* FOX_GAME_H */
