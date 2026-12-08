#include "game.h"
#include "animals.h"
#include "atlas.h"
#include "cfg.h"
#include "font.h"
#include "input.h"
#include "mesher.h"
#include "rigs.h"
#include "save.h"
#include "util.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOAD_RADIUS 3

/* Worlds of this many chunk columns or fewer keep every voxel they ever
 * generated - the custom size tops out at 1024 columns, some 20 MB - because
 * regenerating a column the player merely turns around to would pop. Bigger
 * worlds (the experimental plane has 390625 columns) let columns beyond the
 * visible shell go and rebuild them from the seed and the edit log when the
 * player walks back. */
#define KEEP_ALL_COLUMNS 4096

static void say(Game *g, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g->status, sizeof(g->status), fmt, ap);
  va_end(ap);
  g->status_time = 3.0f;
}

/* ------------------------------------------------------------------ menus */

static void inv_open(Game *g); /* defined with the inventory screen below */
static void inv_frame(Game *g, const Intent *in);

static void menu_reset(Menu *m) {
  m->n_items = 0;
  m->sel = 0;
}

static void menu_add(Game *g, const char *label, bool enabled) {
  Menu *m = &g->menu;
  if (m->n_items >= MENU_MAX_ITEMS) return;
  m->item[m->n_items].label = label;
  m->item[m->n_items].enabled = enabled;
  /* the cursor rests on the first row that can actually be picked */
  if (m->sel == 0 && !enabled) m->sel = -1;
  else if (m->sel < 0 && enabled) m->sel = m->n_items;
  m->n_items++;
}

static void menu_move(Menu *m, int dir) {
  if (m->n_items <= 0) return;
  int i = m->sel;
  for (int step = 0; step < m->n_items; ++step) {
    i = (i + dir + m->n_items) % m->n_items;
    if (m->item[i].enabled) break;
  }
  m->sel = i;
}

/* Rows shared by the title and the NEW WORLD screen. Labels stay static so a
 * menu item can point at one string; dimming comes from `enabled`. */
/* The LOAD WORLD list, filled when the page opens so a long file list never
 * costs a disk scan per frame. Newest first; the last row is BACK. */
static SaveInfo g_lw[SAVE_LIST_MAX];
static int g_lw_n = 0;
static int g_lw_row = 0;

static void open_loadw(Game *g) {
  g_lw_n = save_list(g_lw, SAVE_LIST_MAX);
  g_lw_row = 0;
  g->load_pick[0] = '\0';
  g->state = FOX_LOADW;
}

static void build_title_menu(Game *g) {
  bool have = save_exists();
  menu_reset(&g->menu);
  /* Continue sits on top: a returning player's first press should be their own
   * world again. LOAD WORLD browses the saved ones; NEW WORLD and SETTINGS
   * follow. Without a save on disk the cursor lands on NEW WORLD. */
  menu_add(g, "CONTINUE LAST PLAYED", have);
  menu_add(g, "LOAD WORLD", have);
  menu_add(g, "NEW WORLD", true);
  menu_add(g, "SETTINGS", true);
  g->menu.sel = have ? 0 : 2;
}

static void build_pause_menu(Game *g) {
  menu_reset(&g->menu);
  menu_add(g, "RESUME", true);
  menu_add(g, "SAVE", true);
  menu_add(g, "HELP", true);
  menu_add(g, "SETTINGS", true);
  menu_add(g, "QUIT", true);
}

/* ------------------------------------------------------------------ settings */

/* Tap steps one row; holding keeps going after a short delay. Both directions
 * collapse to a single one per frame, so a dpad and a stick reporting at the
 * same time cannot skip a row - the mistake the carousel made before it got
 * hold-to-spin. Returns the steps to apply this frame, 0 when none are due. */
static int repeat_step(Repeat *r, bool neg, bool pos, float dt) {
  int dir = 0;
  if (neg) dir -= 1;
  if (pos) dir += 1;
  if (dir == 0) {
    r->dir = 0;
    return 0;
  }
  if (dir != r->dir) { /* a fresh press: step now, start the hold timer */
    r->dir = dir;
    r->hold_t = 0.0f;
    r->rep_t = 0.0f;
    return dir;
  }
  r->hold_t += dt;
  r->rep_t += dt;
  if (r->hold_t >= 0.30f && r->rep_t >= 0.10f) {
    r->rep_t = 0.0f;
    return dir;
  }
  return 0;
}

/* The Settings page is a stack of pages. The top keeps the things a player
 * tweaks most - the herd, the sneak mode - and a door into each group; the
 * groups hold every remaining option in cutecraft.cfg, because the handheld
 * has no text editor: anything in the file has to be on the page. The keybind
 * sub menu keeps its own small table plus the capture flow. PREV/NEXT stay on
 * the d-pad - they pick blocks, and the help screen lists them - so they are
 * not remappable up here. */
enum {
  OP_ANIMALS = 0, OP_FLEE, OP_SNEAK, OP_SENSX, OP_SENSY, OP_DZM, OP_DZL,
  OP_INVX, OP_INVI, OP_SWAP, OP_DPAD, OP_FOV, OP_TDIST, OP_THEIGH, OP_FPS,
  OP_SCALE, OP_VDIST, OP_FPSH, OP_SOUND, OP_VOL, OP_DAY, OP_DAYLEN, OP_AUTO, OP_AUTOJ,
};
enum { SK_DIAL, SK_TOGGLE, SK_CYCLE, SK_SUB, SK_KEYS, SK_BACK };
enum { PG_MAIN = 0, PG_INPUT, PG_CAMERA, PG_VIDEO, PG_AUDIO, PG_TIME, PG_COUNT };
/* The keybind sub page lists every action, in Action-enum order, plus a BACK row:
 * row i binds action i. Nothing may hide here - a missing row is an action the
 * player can never rebind. */
enum { SETB_BACK = ACT_COUNT, SETB_ROWS = ACT_COUNT + 1 };

typedef struct {
  const char *label;
  uint8_t kind; /* SK_* */
  uint8_t opt;  /* OP_* for dial / toggle / cycle rows */
  uint8_t page; /* PG_* for a sub page row */
} SetRow;

static const SetRow k_pg_main[] = {
    {"MAX ANIMALS", SK_DIAL, OP_ANIMALS, 0},
    {"ANIMAL FLEE", SK_CYCLE, OP_FLEE, 0},
    {"SNEAK", SK_TOGGLE, OP_SNEAK, 0},
    {"AUTO JUMP", SK_TOGGLE, OP_AUTOJ, 0},
    {"INPUT", SK_SUB, 0, PG_INPUT},
    {"CAMERA", SK_SUB, 0, PG_CAMERA},
    {"VIDEO", SK_SUB, 0, PG_VIDEO},
    {"AUDIO", SK_SUB, 0, PG_AUDIO},
    {"TIME", SK_SUB, 0, PG_TIME},
    {"KEYBINDS", SK_KEYS, 0, 0},
    {"BACK", SK_BACK, 0, 0},
};
static const SetRow k_pg_input[] = {
    {"LOOK SENS X", SK_DIAL, OP_SENSX, 0},
    {"LOOK SENS Y", SK_DIAL, OP_SENSY, 0},
    {"DEADZ MOVE", SK_DIAL, OP_DZM, 0},
    {"DEADZ LOOK", SK_DIAL, OP_DZL, 0},
    {"INVERT X", SK_TOGGLE, OP_INVX, 0},
    {"INVERT Y", SK_TOGGLE, OP_INVI, 0},
    {"SWAP STICKS", SK_TOGGLE, OP_SWAP, 0},
    {"DPAD LOOK", SK_TOGGLE, OP_DPAD, 0},
    {"BACK", SK_BACK, 0, 0},
};
static const SetRow k_pg_camera[] = {
    {"FOV", SK_DIAL, OP_FOV, 0},
    {"3RD DIST", SK_DIAL, OP_TDIST, 0},
    {"3RD HEIGHT", SK_DIAL, OP_THEIGH, 0},
    {"BACK", SK_BACK, 0, 0},
};
static const SetRow k_pg_video[] = {
    {"FPS CAP", SK_DIAL, OP_FPS, 0},
    {"RENDER SCALE", SK_DIAL, OP_SCALE, 0},
    {"VIEW DIST", SK_DIAL, OP_VDIST, 0},
    {"SHOW FPS", SK_TOGGLE, OP_FPSH, 0},
    {"BACK", SK_BACK, 0, 0},
};
static const SetRow k_pg_audio[] = {
    {"SOUND", SK_TOGGLE, OP_SOUND, 0},
    {"VOLUME", SK_DIAL, OP_VOL, 0},
    {"BACK", SK_BACK, 0, 0},
};
static const SetRow k_pg_time[] = {
    {"DAY / NIGHT", SK_TOGGLE, OP_DAY, 0},
    {"DAY LENGTH", SK_DIAL, OP_DAYLEN, 0},
    {"AUTOSAVE", SK_DIAL, OP_AUTO, 0},
    {"BACK", SK_BACK, 0, 0},
};
static const SetRow *const k_pages[PG_COUNT] = {k_pg_main, k_pg_input, k_pg_camera,
                                                k_pg_video, k_pg_audio, k_pg_time};
static const char *const k_page_names[PG_COUNT] = {"SETTINGS", "INPUT", "CAMERA", "VIDEO", "AUDIO", "TIME"};
#define ARRAY_LEN(a) ((int)(sizeof(a) / sizeof((a)[0])))
/* k_pages holds pointers, so sizeof on it cannot count rows: the counts live
 * in their own table. */
static const int k_page_n[PG_COUNT] = {ARRAY_LEN(k_pg_main), ARRAY_LEN(k_pg_input),
                                       ARRAY_LEN(k_pg_camera), ARRAY_LEN(k_pg_video),
                                       ARRAY_LEN(k_pg_audio), ARRAY_LEN(k_pg_time)};

/* Where a row kind sits on the top page, so the keybind sub menu can return
 * the cursor to it without hard-coding an index the table could move. */
static int main_row_of(int kind) {
  for (int i = 0; i < k_page_n[PG_MAIN]; ++i)
    if (k_pg_main[i].kind == kind) return i;
  return 0;
}

/* Display names for the keybind page, indexed by Action (see cfg.h). */
static const char *k_set_names[ACT_COUNT] = {
    [ACT_JUMP] = "JUMP",       [ACT_SNEAK] = "SNEAK",      [ACT_BREAK] = "BREAK",
    [ACT_PLACE] = "PLACE",     [ACT_FLY] = "FLY",          [ACT_VIEW] = "VIEW",
    [ACT_PREV] = "PREV",       [ACT_NEXT] = "NEXT",        [ACT_MENU] = "MENU",
    [ACT_HELP] = "HELP",       [ACT_INVENTORY] = "INVENTORY", [ACT_PICK] = "PICK",
    [ACT_QUIT] = "QUIT",
};

/* Every change lands on disk at once: a wrong tap on a small pad must not
 * survive a reboot, and the file stays the same shape the parser reads. */
static void settings_save(Game *g) {
  char path[512];
  snprintf(path, sizeof(path), "%s/cutecraft.cfg", cfg_data_dir());
  if (cfg_save(&cfg, path)) return;
  say(g, "COULD NOT SAVE SETTINGS");
}

/* One left/right press on a dial row. Ranges mirror what cfg.c clamps to, so
 * what the page dials and what the file accepts are the same numbers. */
static void opt_dial(Game *g, int opt, int h) {
  switch (opt) {
  case OP_ANIMALS: cfg.animal_limit = fox_clampi(cfg.animal_limit + h * 2, ANIMAL_LIMIT_MIN, ANIMAL_LIMIT_MAX); break;
  case OP_SENSX: cfg.look_sens_x = fox_clampf(cfg.look_sens_x + h * 0.1f, 0.5f, 6.0f); break;
  case OP_SENSY: cfg.look_sens_y = fox_clampf(cfg.look_sens_y + h * 0.1f, 0.5f, 6.0f); break;
  case OP_DZM: cfg.deadzone_move = fox_clampf(cfg.deadzone_move + h * 0.02f, 0.0f, 0.5f); break;
  case OP_DZL: cfg.deadzone_look = fox_clampf(cfg.deadzone_look + h * 0.02f, 0.0f, 0.5f); break;
  case OP_FOV: cfg.fov_deg = fox_clampf(cfg.fov_deg + h, 60.0f, 100.0f); break;
  case OP_TDIST: cfg.third_dist = fox_clampf(cfg.third_dist + h * 0.2f, 2.0f, 8.0f); break;
  case OP_THEIGH: cfg.third_height = fox_clampf(cfg.third_height + h * 0.2f, 0.0f, 3.0f); break;
  case OP_FPS: cfg.fps_cap = fox_clampi(cfg.fps_cap + h * 30, 0, 240); break;
  case OP_SCALE: cfg.render_scale_pct = fox_clampi(cfg.render_scale_pct + h * 10, 40, 100); break;
  case OP_VDIST: cfg.view_dist = fox_clampi(cfg.view_dist + h * 8, 0, 256); break;
  case OP_VOL: cfg.volume_pct = fox_clampi(cfg.volume_pct + h * 5, 0, 100); break;
  case OP_DAYLEN: cfg.day_length_sec = fox_clampf(cfg.day_length_sec + h * 60.0f, 60.0f, 1200.0f); break;
  case OP_AUTO: cfg.autosave_sec = fox_clampi(cfg.autosave_sec + h * 30, 0, 600); break;
  default: return;
  }
  settings_save(g);
  sound_play(&g->snd, SFX_MENU);
}

/* Toggles and the flee policy take a single step per press: holding a
 * direction must not rattle a flag back and forth. */
static void opt_flip(Game *g, int opt) {
  switch (opt) {
  case OP_INVX: cfg.invert_x = !cfg.invert_x; break;
  case OP_INVI: cfg.invert_y = !cfg.invert_y; break;
  case OP_SWAP: cfg.swap_sticks = !cfg.swap_sticks; break;
  case OP_DPAD: cfg.dpad_look = !cfg.dpad_look; break;
  case OP_FPSH: cfg.show_fps = !cfg.show_fps; break;
  case OP_SOUND: cfg.sound = !cfg.sound; break;
  case OP_DAY: cfg.day_night = !cfg.day_night; break;
  case OP_SNEAK: cfg.sneak_hold = !cfg.sneak_hold; break;
  case OP_AUTOJ: cfg.auto_jump = !cfg.auto_jump; break;
  case OP_FLEE: cfg.animals_flee = (cfg.animals_flee + 1) % FLEE_COUNT; break;
  default: return;
  }
  settings_save(g);
  sound_play(&g->snd, SFX_MENU);
}

static void opt_fmt(int opt, char *buf, size_t n) {
  switch (opt) {
  case OP_ANIMALS: snprintf(buf, n, "%d", cfg.animal_limit); break;
  case OP_FLEE: snprintf(buf, n, "%s", flee_label(cfg.animals_flee)); break;
  case OP_SNEAK: snprintf(buf, n, "%s", cfg.sneak_hold ? "HOLD" : "TOGGLE"); break;
  case OP_AUTOJ: snprintf(buf, n, "%s", cfg.auto_jump ? "ON" : "OFF"); break;
  case OP_SENSX: snprintf(buf, n, "%.1f", cfg.look_sens_x); break;
  case OP_SENSY: snprintf(buf, n, "%.1f", cfg.look_sens_y); break;
  case OP_DZM: snprintf(buf, n, "%.2f", cfg.deadzone_move); break;
  case OP_DZL: snprintf(buf, n, "%.2f", cfg.deadzone_look); break;
  case OP_INVX: snprintf(buf, n, "%s", cfg.invert_x ? "ON" : "OFF"); break;
  case OP_INVI: snprintf(buf, n, "%s", cfg.invert_y ? "ON" : "OFF"); break;
  case OP_SWAP: snprintf(buf, n, "%s", cfg.swap_sticks ? "ON" : "OFF"); break;
  case OP_DPAD: snprintf(buf, n, "%s", cfg.dpad_look ? "ON" : "OFF"); break;
  case OP_FPSH: snprintf(buf, n, "%s", cfg.show_fps ? "ON" : "OFF"); break;
  case OP_SOUND: snprintf(buf, n, "%s", cfg.sound ? "ON" : "OFF"); break;
  case OP_DAY: snprintf(buf, n, "%s", cfg.day_night ? "ON" : "OFF"); break;
  case OP_FOV: snprintf(buf, n, "%d", (int)cfg.fov_deg); break;
  case OP_TDIST: snprintf(buf, n, "%.1f", cfg.third_dist); break;
  case OP_THEIGH: snprintf(buf, n, "%.1f", cfg.third_height); break;
  case OP_FPS: snprintf(buf, n, cfg.fps_cap ? "%d" : "OFF", cfg.fps_cap); break;
  case OP_SCALE: snprintf(buf, n, "%d", cfg.render_scale_pct); break;
  case OP_VDIST: snprintf(buf, n, cfg.view_dist ? "%d" : "AUTO", cfg.view_dist); break;
  case OP_VOL: snprintf(buf, n, "%d", cfg.volume_pct); break;
  case OP_DAYLEN: snprintf(buf, n, "%.0fs", cfg.day_length_sec); break;
  case OP_AUTO: snprintf(buf, n, cfg.autosave_sec ? "%ds" : "OFF", cfg.autosave_sec); break;
  default: snprintf(buf, n, "?"); break;
  }
}

static void settings_open(Game *g, GameState ret) {
  g->set_return = ret;
  g->set_page = PG_MAIN;
  g->set_row = 0;
  g->set_sub = false;
  g->set_capture = -1;
  g->state = FOX_SETTINGS;
}

static void settings_frame(Game *g, const Intent *in) {
  /* Capture owns the frame: whichever input arrives first becomes the new bind,
   * so the tap cannot also move the cursor or leave the page. START (the menu
   * action) backs out without changing anything. */
  if (g->set_capture >= 0) {
    int a = g->set_capture;
    if (in->press[ACT_MENU]) {
      g->set_capture = -1;
    } else if (in->raw_btn_hit) {
      cfg.binds[a].btn = in->raw_btn;
      cfg.binds[a].btn2 = -1;
      g->set_capture = -1;
      settings_save(g);
      say(g, "%s BOUND", k_set_names[a]);
    } else if (in->raw_key_hit) {
      cfg.binds[a].key = in->raw_key;
      cfg.binds[a].key2 = 0;
      g->set_capture = -1;
      settings_save(g);
      say(g, "%s BOUND", k_set_names[a]);
    }
    return;
  }

  int d = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
  int h = repeat_step(&g->rep_h, in->hold_left, in->hold_right, in->dt);
  bool edge_h = in->nav_left || in->nav_right;
  bool pick = in->press[ACT_JUMP] || in->press[ACT_PLACE];

  if (g->set_sub) {
    /* Row i is action i; the capture flow below owns the next input. */
    if (d) {
      g->set_row = (g->set_row + d + SETB_ROWS) % SETB_ROWS;
      sound_play(&g->snd, SFX_MENU);
    }
    if (pick) {
      if (g->set_row == SETB_BACK) {
        g->set_sub = false;
        g->set_row = main_row_of(SK_KEYS);
        sound_play(&g->snd, SFX_SELECT);
      } else {
        g->set_capture = g->set_row;
        sound_play(&g->snd, SFX_SELECT);
      }
    }
    /* SELECT over a row unbinds its pad side, Backspace the keyboard side:
     * unbinding is a row action and never enters capture, so a stray SELECT
     * cannot rebind anything. During a capture SELECT binds as usual. */
    if (g->set_row < ACT_COUNT) {
      if (in->raw_btn_hit && in->raw_btn == SDL_CONTROLLER_BUTTON_BACK) {
        if (cfg.binds[g->set_row].btn >= 0 || cfg.binds[g->set_row].btn2 >= 0) {
          cfg.binds[g->set_row].btn = -1;
          cfg.binds[g->set_row].btn2 = -1;
          settings_save(g);
          say(g, "%s UNBOUND", k_set_names[g->set_row]);
          sound_play(&g->snd, SFX_SELECT);
        }
      } else if (in->raw_key_hit && in->raw_key == SDLK_BACKSPACE) {
        if (cfg.binds[g->set_row].key || cfg.binds[g->set_row].key2) {
          cfg.binds[g->set_row].key = 0;
          cfg.binds[g->set_row].key2 = 0;
          settings_save(g);
          say(g, "%s UNBOUND", k_set_names[g->set_row]);
          sound_play(&g->snd, SFX_SELECT);
        }
      }
    }
    if (in->press[ACT_SNEAK]) {
      g->set_sub = false;
      g->set_row = main_row_of(SK_KEYS);
    }
    return;
  }

  const SetRow *rows = k_pages[g->set_page];
  int n = k_page_n[g->set_page];
  if (d) {
    g->set_row = (g->set_row + d + n) % n;
    sound_play(&g->snd, SFX_MENU);
  }
  const SetRow *r = &rows[g->set_row];
  if (h && r->kind == SK_DIAL) opt_dial(g, r->opt, h);
  /* One press one step on toggles and the flee policy; holding must not rattle. */
  if (edge_h && (r->kind == SK_TOGGLE || r->kind == SK_CYCLE)) opt_flip(g, r->opt);
  if (pick) {
    if (r->kind == SK_SUB) {
      g->set_page = r->page;
      g->set_row = 0;
      sound_play(&g->snd, SFX_SELECT);
    } else if (r->kind == SK_KEYS) {
      g->set_sub = true;
      g->set_row = 0; /* first action row */
      sound_play(&g->snd, SFX_SELECT);
    } else if (r->kind == SK_BACK) {
      sound_play(&g->snd, SFX_SELECT);
      g->state = g->set_return;
    }
  }
  if (in->press[ACT_SNEAK]) {
    /* B steps one level out: group back to the top, top back to the game. */
    if (g->set_page != PG_MAIN) {
      g->set_page = PG_MAIN;
      g->set_row = 0;
    } else {
      g->state = g->set_return;
    }
  }
}

/* Rebuild the world from scratch with the chosen preset and seed. Called when
 * the player starts a new world or continues a save, so the previous (empty)
 * world is released rather than reused. The log has to be complete before any
 * chunk generates - a loaded edit could sit in an already generated chunk. */
static bool rebuild_world(Game *g, WorldPreset preset, uint32_t seed) {
  hud_free(&g->hud);
  if (g->tex_font) glDeleteTextures(1, &g->tex_font);
  if (g->tex_atlas) glDeleteTextures(1, &g->tex_atlas);
  renderer_free(&g->rend);
  world_free(&g->world);
  memset(&g->world, 0, sizeof(g->world));
  memset(&g->rend, 0, sizeof(g->rend));
  g->tex_atlas = g->tex_font = 0;
  g->evict_at = 0; /* the new grid has its own shape; start the sweep over */
  if (!world_init(&g->world, preset, seed)) return false;
  if (!renderer_init(&g->rend, &g->world)) return false;
  atlas_build(&g->tex_atlas, &g->tex_font);
  renderer_set_atlas(&g->rend, g->tex_atlas, g->tex_font);
  hud_init(&g->hud);
  player_init(&g->player, &g->world);
  herd_init(&g->herd, &g->world);
  cfg.preset = preset;
  cfg.seed = seed;
  return true;
}

static void start_new_world(Game *g) {
  uint32_t seed = g->nw.seed_locked ? g->nw.seed
                                    : fox_hash3((int)g->nw.preset, (int)g->elapsed, 77, cfg.seed);
  if (!rebuild_world(g, g->nw.preset, seed)) {
    say(g, "COULD NOT CREATE WORLD");
    g->state = FOX_TITLE;
    return;
  }
  if (g->nw.name[0]) snprintf(g->world_name, sizeof(g->world_name), "%s", g->nw.name);
  else snprintf(g->world_name, sizeof(g->world_name), "%s", world_spec(g->nw.preset)->name);
  fox_log("new world: %s (%s) seed %u", g->world_name, world_spec(g->nw.preset)->name, seed);
  game_enter_world(g);
}

/* Load one specific save file: read it whole, rebuild the terrain from its
 * preset, seed and footprint, then put the saved edits and player on top. */
static void continue_game_path(Game *g, const char *path) {
  char msg[96];
  SaveGame *sg = save_read_path(path, msg, sizeof(msg));
  if (!sg) {
    say(g, "%s", msg);
    return;
  }
  WorldPreset preset;
  uint32_t seed;
  int sx, sz;
  save_meta(sg, &preset, &seed, &sx, &sz);
  /* A custom world is rebuilt at the footprint it was saved with, not whatever
   * the New World page happens to hold now, or its far edits would fall
   * outside the world and be dropped. */
  if (preset == WP_CUSTOM) world_spec_set_custom(sx, WORLD_HEIGHT, sz);
  if (!rebuild_world(g, preset, seed)) {
    say(g, "LOAD FAILED: COULD NOT CREATE WORLD");
    save_release(sg);
    return;
  }
  /* Fill the log before anything streams (see rebuild_world). */
  world_edits_suppress(&g->world, true);
  save_apply(g, sg);
  world_edits_suppress(&g->world, false);
  save_release(sg);
  game_enter_world(g);
}

static void continue_game(Game *g) {
  char path[SAVE_PATH_MAX];
  if (!save_last_path(path, sizeof(path))) {
    say(g, "NO SAVE");
    return;
  }
  continue_game_path(g, path);
}

static void do_save(Game *g) {
  char msg[96];
  save_write(g, msg, sizeof(msg));
  g->autosave_t = 0.0f;
  say(g, "%s", msg);
}

/* --------------------------------------------------------------- streaming */

/* Walks chunks in rings around the player so the closest work happens first.
 * Returns true when something inside max_r is still missing. */
static bool stream_update(Game *g, int gen_budget, int mesh_budget, int max_r) {
  World *w = &g->world;
  int pcx = (int)(g->player.pos.x / CHUNK_XZ);
  int pcz = (int)(g->player.pos.z / CHUNK_XZ);
  bool pending = false;

  /* dirty chunks (the player just edited them) get remeshed before anything */
  int mleft = mesh_budget;
  for (int r = 0; r <= fox_maxi(2, max_r) && mleft > 0; ++r) {
    for (int cz = pcz - r; cz <= pcz + r && mleft > 0; ++cz) {
      for (int cx = pcx - r; cx <= pcx + r && mleft > 0; ++cx) {
        if (fox_maxi(abs(cx - pcx), abs(cz - pcz)) != r) continue;
        if (!chunk_inb(w, cx, cz)) continue;
        Chunk *c = world_chunk(w, cx, cz);
        if (!c || !c->gen || !c->dirty) continue;
        if (!world_neighbours_ready(w, cx, cz)) continue;
        mesh_build_chunk(w, cx, cz, &g->rend.scratch);
        renderer_upload_chunk(&g->rend, w, cx, cz, &g->rend.scratch);
        c->dirty = false;
        c->has_mesh = true;
        mleft--;
      }
    }
  }

  int gleft = gen_budget;
  int gen_r = max_r + 1; /* meshing ring max_r needs ring max_r+1 generated */
  for (int r = 0; r <= gen_r; ++r) {
    for (int cz = pcz - r; cz <= pcz + r; ++cz) {
      for (int cx = pcx - r; cx <= pcx + r; ++cx) {
        int d = fox_maxi(abs(cx - pcx), abs(cz - pcz));
        if (d != r) continue;
        if (!chunk_inb(w, cx, cz)) continue;
        Chunk *c = world_chunk(w, cx, cz);
        if (!c) continue;
        if (!c->gen) {
          pending = true;
          if (gleft > 0) {
            world_generate_chunk(w, cx, cz);
            gleft--;
          }
          continue;
        }
        if (!c->has_mesh && r <= max_r) {
          pending = true;
          if (!world_neighbours_ready(w, cx, cz)) continue;
          if (mleft > 0) {
            mesh_build_chunk(w, cx, cz, &g->rend.scratch);
            renderer_upload_chunk(&g->rend, w, cx, cz, &g->rend.scratch);
            c->has_mesh = true;
            c->dirty = false;
            mleft--;
          }
        }
      }
    }
  }

  /* Let go of the chunks behind the player. A full-grid pass every call would
   * cost one visit per chunk - 390k on the experimental plane - so a cursor
   * walks the linear chunk grid a slice at a time and wraps: every column is
   * checked about once a second, however big the world. Meshes go as soon as a
   * column leaves sight; on worlds too big to hold, the voxels go with them a
   * chunk further out, and the seed plus the edit log rebuild the column when
   * the player walks back. Worlds that fit keep every voxel they ever made -
   * regenerating a column the player merely turns around to would pop. */
  int total = w->gx * w->gz;
  if (g->evict_at >= total) g->evict_at = 0;
  int slice = fox_maxi(512, total / 60); /* a full sweep in about a second */
  bool keep_voxels = (size_t)total <= KEEP_ALL_COLUMNS;
  for (int k = 0; k < slice; ++k) {
    int idx = g->evict_at;
    g->evict_at = (idx + 1 == total) ? 0 : idx + 1;
    int cx = idx % w->gx;
    int cz = idx / w->gx;
    int d = fox_maxi(abs(cx - pcx), abs(cz - pcz));
    if (d <= max_r + 2) continue;
    Chunk *c = &w->chunks[idx];
    if (c->has_mesh) {
      c->has_mesh = false;
      renderer_free_chunk(&g->rend, cx, cz);
    }
    if (!keep_voxels && d > max_r + 3 && c->v) {
      free(c->v);
      c->v = NULL;
      c->gen = 0;
      c->dirty = 0;
      c->top = 0;
    }
  }
  return pending;
}

/* ------------------------------------------------------------- interaction */

static bool place_intersects_player(const Player *p, int bx, int by, int bz) {
  float x0 = (float)bx, y0 = (float)by, z0 = (float)bz;
  float px0 = p->pos.x - P_HALF_W, px1 = p->pos.x + P_HALF_W;
  float py0 = p->pos.y, py1 = p->pos.y + P_HEIGHT;
  float pz0 = p->pos.z - P_HALF_W, pz1 = p->pos.z + P_HALF_W;
  return (x0 < px1 && x0 + 1.0f > px0) && (y0 < py1 && y0 + 1.0f > py0) &&
         (z0 < pz1 && z0 + 1.0f > pz0);
}


static bool is_door(Block b) { return b == BLK_DOOR || b == BLK_DOOR_OPEN; }
static bool is_gate(Block b) { return b == BLK_GATE || b == BLK_GATE_OPEN; }

/* The raycast hands back a face normal; the effect code wants the atlas face
 * index so a chip is cut from the side that was actually struck. */
static int face_from_normal(int nx, int ny, int nz) {
  if (ny > 0) return FACE_YP;
  if (ny < 0) return FACE_YM;
  if (nx > 0) return FACE_XP;
  if (nx < 0) return FACE_XM;
  if (nz > 0) return FACE_ZP;
  return FACE_ZM;
}

static Block block_under(const Game *g) {
  const Player *p = &g->player;
  return world_get(&g->world, (int)floorf(p->pos.x), (int)floorf(p->pos.y - 0.1f),
                   (int)floorf(p->pos.z));
}

/* Footfalls and the landing thud, both derived from the walk cycle rather than
 * a timer, so a rabbit-hopping player and a sneaking one sound different. */
static void body_sounds(Game *g, float dt) {
  Player *p = &g->player;

  if (!p->on_ground && p->vel.y < 0.0f) g->fall_speed = -p->vel.y;

  if (p->on_ground && !g->was_ground) {
    float v = g->fall_speed;
    if (v > 2.0f) {
      sound_play(&g->snd, v > 8.0f ? SFX_LAND : SFX_STEP);
      int n = v > 8.0f ? 6 : 3;
      particles_dust(&g->fx, p->pos, block_under(g), n);
    }
    g->fall_speed = 0.0f;
  } else if (p->on_ground && g->was_ground && !p->flying) {
    float d = p->walk_phase - g->step_phase;
    if (d < 0.0f) d += 1000.0f; /* the animation counter wraps on purpose */
    g->step_acc += d;
    /* One footfall per stride, not per animation unit. The phase counter runs
     * at speed*2.4, so a 0.5 threshold fired twenty times a second while
     * walking - a burst, not footsteps. A stride of five phase units puts a
     * walk near two per second and a sneak near one, which is what a walk
     * sounds like. */
    const float stride = 5.0f;
    while (g->step_acc >= stride) {
      g->step_acc -= stride;
      sound_play(&g->snd, SFX_STEP);
      if (p->speed01 > 0.35f) particles_dust(&g->fx, p->pos, block_under(g), 2);
    }
  }
  /* Airborne or flying there is no stride to bank: letting the accumulator
   * grow in flight fired a burst of footfalls the moment the wings folded. */
  if (!p->on_ground || p->flying) g->step_acc = 0.0f;
  g->step_phase = p->walk_phase;
  g->was_ground = p->on_ground;
  (void)dt;
}


/* Swing a gate or door: flip the closed/open ids, and for a door flip both
 * cells of the pair. Closing checks the player is not standing in the path. */
void swing_at(Game *g, int tx, int ty, int tz) {
  World *w = &g->world;
  Player *p = &g->player;
  Block tgt = world_get(w, tx, ty, tz);
  if (!is_gate(tgt) && !is_door(tgt)) return;
  bool swing = true;
  if (tgt == BLK_GATE_OPEN || tgt == BLK_DOOR_OPEN) {
    swing = !place_intersects_player(p, tx, ty, tz);
    if (is_door(tgt))
      swing = swing && !place_intersects_player(p, tx, ty + 1, tz) &&
              !place_intersects_player(p, tx, ty - 1, tz);
  }
  if (!swing) return;
  if (tgt == BLK_GATE) world_set(w, tx, ty, tz, BLK_GATE_OPEN);
  else if (tgt == BLK_GATE_OPEN) world_set(w, tx, ty, tz, BLK_GATE);
  else {
    Block pair = tgt == BLK_DOOR ? BLK_DOOR_OPEN : BLK_DOOR;
    world_set(w, tx, ty, tz, pair);
    if (is_door(world_get(w, tx, ty + 1, tz))) world_set(w, tx, ty + 1, tz, pair);
    if (is_door(world_get(w, tx, ty - 1, tz))) world_set(w, tx, ty - 1, tz, pair);
  }
  sound_play(&g->snd, SFX_PLACE);
  p->act_cooldown = 0.22f;
}

/* Break and build against whatever the frame's camera ray picked. This used to
 * re-aim from the fox's own eye after every change to refresh the outline, which
 * moved the mark off the crosshair for as long as a button was held; the next
 * frame picks again anyway, and the cooldown between actions is much longer. */
static void interact(Game *g, const Intent *in) {
  World *w = &g->world;
  Player *p = &g->player;

  if (in->press[ACT_NEXT]) p->sel = (p->sel + 1) % HOTBAR_SLOTS;
  if (in->press[ACT_PREV]) p->sel = (p->sel + HOTBAR_SLOTS - 1) % HOTBAR_SLOTS;
  if (in->hotbar_pick >= 0 && in->hotbar_pick < HOTBAR_SLOTS) p->sel = in->hotbar_pick;

  if (in->press[ACT_PICK] && p->has_target && p->target != BLK_AIR &&
      p->target != BLK_WATER) {
    /* pick block: the aimed block goes to the held slot, or selects the
     * slot that already holds it. An open door or gate is picked as its
     * closed form - the open state is not a placeable item. */
    Block tgt = p->target;
    if (tgt == BLK_DOOR_OPEN) tgt = BLK_DOOR;
    else if (tgt == BLK_GATE_OPEN) tgt = BLK_GATE;
    int found = -1;
    for (int i = 0; i < HOTBAR_SLOTS; ++i)
      if ((Block)p->hotbar[i] == tgt) { found = i; break; }
    if (found >= 0) p->sel = found;
    else p->hotbar[p->sel] = (int)tgt;
    return;
  }
  /* R2 is the use button out in the world: it swings the aimed door or gate.
   * Inside the inventory the same trigger cycles the category tabs, and the
   * two screens never overlap, so the double duty cannot clash. The place
   * key still swings them too, for anyone used to that. */
  if (in->trig_r_press && p->act_cooldown <= 0.0f && p->has_target) {
    Block tgt = world_get(w, p->tx, p->ty, p->tz);
    if (is_gate(tgt) || is_door(tgt)) {
      swing_at(g, p->tx, p->ty, p->tz);
      return;
    }
  }
  if (in->act[ACT_BREAK] && p->act_cooldown <= 0.0f) {
    if (p->has_target && p->target != BLK_WATER) {
      Block b = p->target;
      world_set(w, p->tx, p->ty, p->tz, BLK_AIR);
      /* a door is two cells: digging one half takes the other with it */
      if (is_door(b)) {
        if (is_door(world_get(w, p->tx, p->ty + 1, p->tz)))
          world_set(w, p->tx, p->ty + 1, p->tz, BLK_AIR);
        else if (is_door(world_get(w, p->tx, p->ty - 1, p->tz)))
          world_set(w, p->tx, p->ty - 1, p->tz, BLK_AIR);
      }
      /* The bar is a palette of what you can build with, not a pile of what you
         have dug: digging leaves your selection exactly where it was. */
      particles_break(&g->fx, v3((float)p->tx, (float)p->ty, (float)p->tz),
                      face_from_normal(p->nx, p->ny, p->nz), b, 12);
      sound_play(&g->snd, SFX_BREAK);
      p->act_cooldown = 0.22f;
    }
  } else if (in->act[ACT_PLACE] && p->act_cooldown <= 0.0f) {
    /* use key on a gate or door swings it instead of building against it */
    Block tgt = p->has_target ? world_get(w, p->tx, p->ty, p->tz) : BLK_AIR;
    if (is_gate(tgt) || is_door(tgt)) {
      swing_at(g, p->tx, p->ty, p->tz);
      return;
    }
    Block put = (Block)p->hotbar[p->sel];
    /* an open door or gate left in an older hotbar places as its closed form */
    if (put == BLK_DOOR_OPEN) put = BLK_DOOR;
    else if (put == BLK_GATE_OPEN) put = BLK_GATE;
    /* A stair places with its open side toward the player: the rise goes
     * away from the look direction, so the low half lands in front of them
     * and the step reads as meant to be climbed from where they stand. */
    if (k_blocks[put].shape == SHAPE_STAIR) put = world_stair_orient(put, p->yaw);
    if (put != BLK_AIR && world_inb(w, p->tx, p->ty, p->tz)) {
      /* Aiming at water writes into the water itself - that is the only way
       * to drain a pool you dislike, so a solid block replaces it instead of
       * floating in the air above. */
      int bx = p->tx, by = p->ty, bz = p->tz;
      if (world_get(w, bx, by, bz) != BLK_WATER) {
        bx += p->nx;
        by += p->ny;
        bz += p->nz;
      }
      if (world_inb(w, bx, by, bz)) {
        if (put == BLK_DOOR) {
          bool room = (world_get(w, bx, by + 1, bz) == BLK_AIR ||
                       world_get(w, bx, by + 1, bz) == BLK_WATER) &&
                      world_solid_at(w, bx, by - 1, bz) &&
                      !place_intersects_player(p, bx, by, bz) &&
                      !place_intersects_player(p, bx, by + 1, bz);
          if (room) {
            world_set(w, bx, by, bz, BLK_DOOR);
            world_set(w, bx, by + 1, bz, BLK_DOOR);
            sound_play(&g->snd, SFX_PLACE);
            p->act_cooldown = 0.22f;
          }
        } else {
        Block cur = world_get(w, bx, by, bz);
        bool solid = k_blocks[put].solid;
        /* Ground plants need something solid underneath; vines need a solid
         * side to hang from. Without this they would float in mid-air. */
        bool site_ok = true;
        if (k_blocks[put].place_on == 1) {
          site_ok = world_solid_at(w, bx, by - 1, bz);
        } else if (k_blocks[put].place_on == 2) {
          site_ok = world_solid_at(w, bx + 1, by, bz) || world_solid_at(w, bx - 1, by, bz) ||
                    world_solid_at(w, bx, by, bz + 1) || world_solid_at(w, bx, by, bz - 1);
        } else if (k_blocks[put].place_on == 3) {
          site_ok = world_solid_at(w, bx, by + 1, bz);
        }
        if (site_ok && (cur == BLK_AIR || cur == BLK_WATER) &&
            !(solid && place_intersects_player(p, bx, by, bz))) {
          world_set(w, bx, by, bz, put);
          sound_play(&g->snd, SFX_PLACE);
          p->act_cooldown = 0.22f;
        }
        }
      }
    }
  }
}

/* -------------------------------------------------------------- lifecycle */

bool game_init(Game *g, WorldPreset preset, uint32_t seed) {
  memset(g, 0, sizeof(*g));
  g->player_species = SPECIES_FOX; /* default form; the picker changes it per run */
  double t0 = fox_now();
  if (!world_init(&g->world, preset, seed)) {
    fox_log("world_init failed");
    return false;
  }
  if (!renderer_init(&g->rend, &g->world)) {
    fox_log("renderer_init failed");
    return false;
  }
  if (fox_log_verbose()) fox_log("load: world_init %.0f ms", (fox_now() - t0) * 1000.0);

  /* Effects come up before anything can fail: sound_init leaves the struct
     inert when there is no output, and the game plays silently. */
  particles_init(&g->fx, seed);
  if (!sound_init(&g->snd, 22050, (float)cfg.volume_pct / 100.0f))
    fox_log("sound: unavailable, continuing without it");
  else if (!cfg.sound) sound_set_enabled(&g->snd, 0);
  double t1 = fox_now();
  atlas_build(&g->tex_atlas, &g->tex_font);
  renderer_set_atlas(&g->rend, g->tex_atlas, g->tex_font);
  if (fox_log_verbose()) fox_log("load: textures %.0f ms", (fox_now() - t1) * 1000.0);
  hud_init(&g->hud);
  player_init(&g->player, &g->world);
  herd_init(&g->herd, &g->world);
  g->time_of_day = cfg.day_night ? 0.28f : 0.25f;
  sky_update(&g->sky, g->time_of_day, cfg.day_night);
  g->state = FOX_LOAD;
  return true;
}

void game_show_title(Game *g) {
  g->nw.preset = cfg.preset;
  g->nw.seed = cfg.seed;
  g->nw.seed_locked = false;
  g->nw.name[0] = '\0';
  g->nw_kb.open = false;
  g->nw_kb.text[0] = '\0';
  g->nw_kb.r = g->nw_kb.c = 0;
  g->nw.row = 0;
  {
    int sx, sy, sz;
    world_spec_custom(&sx, &sy, &sz);
    g->nw.csx = sx;
  }
  build_title_menu(g);
  g->state = FOX_TITLE;
}

bool game_enter_world(Game *g) {
  g->state = FOX_LOAD;
  g->autosave_t = 0.0f;
  g->confirm_exit = false;
  if (!g->world_name[0])
    snprintf(g->world_name, sizeof(g->world_name), "%s", world_spec(g->world.preset)->name);
  double t2 = fox_now();
  int guard = 0;
  while (stream_update(g, 6, 6, LOAD_RADIUS) && guard < 20000) {
    guard++;
    if (fox_log_verbose() && guard % 50 == 0)
      fox_log("load: %d passes, %.0f ms", guard, (fox_now() - t2) * 1000.0);
  }
  /* warm the visible shell so the first frame is already a landscape */
  int vr = fox_maxi(3, cfg.view_dist ? cfg.view_dist / CHUNK_XZ : g->world.spec->view_dist / CHUNK_XZ);
  stream_update(g, 0, 4, vr);
  g->state = FOX_PLAY;
  fox_log("world ready: %dx%dx%d, %d chunks generated", g->world.spec->sx, g->world.height,
          g->world.spec->sz, g->world.gen_count);
  say(g, "%s world ready", g->world.spec->name);
  return true;
}

void game_free(Game *g) {
  sound_shutdown(&g->snd);
  hud_free(&g->hud);
  if (g->tex_font) glDeleteTextures(1, &g->tex_font);
  if (g->tex_atlas) glDeleteTextures(1, &g->tex_atlas);
  renderer_free(&g->rend);
  world_free(&g->world);
}

/* The NEW WORLD screen: preset on one row, seed on the next. Left/right adjust
 * the highlighted row; the seed is a number you step by one, or type nothing -
 * random when it starts at 0 and the player did not pass --seed. */
/* Every cursor move goes through here so the click is identical on pad and
 * keyboard; the sound is the only feedback a small screen can offer. */
static void menu_step(Game *g, int dir) {
  menu_move(&g->menu, dir);
  sound_play(&g->snd, SFX_MENU);
}



/* The NEW WORLD screen is a stack of rows: NAME, SIZE, SEED, plus two sub-rows
 * (SIDES / HEIGHT) while the custom size is on. Left/right adjusts the
 * highlighted row; NAME opens the on-screen keyboard. The seed steps by one, or
 * by a hundred once it is big enough to want it. The herd limit lives on the
 * Settings page now - it is a global preference, not part of a world. */

/* Logical rows. The physical layout inserts SIDES between SIZE and SEED when
 * the custom size is on, so a row number means different things on the two
 * layouts and everything goes through nw_row_at(). Height is not a row: every
 * world is WORLD_HEIGHT tall. The last row is the CREATE button - nothing else
 * on the page starts the world any more. */
enum { NW_NAME = 0, NW_SIZE, NW_SIDES, NW_SEED, NW_CREATE };

static int nw_nrows(const Game *g) { return g->nw.preset == WP_CUSTOM ? 5 : 4; }

static int nw_row_at(const Game *g, int i) {
  if (g->nw.preset != WP_CUSTOM)
    return i < 2 ? i : (i == 2 ? NW_SEED : NW_CREATE);
  return i; /* NAME, SIZE, SIDES, SEED, CREATE line up as-is */
}

static void nw_step(Game *g, int dir) {
  int n = nw_nrows(g);
  g->nw.row = (g->nw.row + dir + n) % n;
  sound_play(&g->snd, SFX_MENU);
}

static void nw_adjust(Game *g, int dir) {
  NewWorldUI *nw = &g->nw;
  switch (nw_row_at(g, nw->row)) {
    case NW_NAME:
      break; /* typed with the keyboard, not dialled */
    case NW_SIZE: {
      int p = (int)nw->preset + dir;
      if (p < 0) p = WP_COUNT - 1;
      if (p >= WP_COUNT) p = 0;
      nw->preset = (WorldPreset)p;
      if (nw->preset == WP_CUSTOM) {
        /* land on CUSTOM with the footprint the custom slot already holds */
        int sx, sy, sz;
        world_spec_custom(&sx, &sy, &sz);
        nw->csx = sx;
      }
      break;
    }
    case NW_SIDES: {
      int sx = nw->csx + dir * CUSTOM_STEP;
      sx = fox_clampi(sx, CUSTOM_SIDE_MIN, CUSTOM_SIDE_MAX);
      nw->csx = sx;
      world_spec_set_custom(sx, WORLD_HEIGHT, sx);
      break;
    }
    case NW_SEED: {
      long s = (long)nw->seed + dir * (nw->seed > 9999 ? 100 : 1);
      if (s < 0) s = 0;
      nw->seed = (uint32_t)s;
      nw->seed_locked = false;
      break;
    }
    case NW_CREATE:
    default:
      break; /* nothing to dial; A on this row starts the world */
  }
}

/* ---------------------------------------------------------------- keyboard */

/* Three letter rows plus a row of words. The keyboard only ever appends, deletes
 * and finishes; what it types lives in k->text while it is open and is copied
 * into nw.name when it closes, which is what the NAME row shows. */
#define KB_ROWS 4
#define KB_COLS 10
static const char *kb_row_letters(int r) {
  static const char *rows[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
  return rows[r];
}
static const char *kb_row_words(int r) {
  static const char *words[3] = {"SPACE", "DEL", "DONE"};
  return words[r];
}
static int kb_row_len(int r) {
  if (r < 3) return (int)strlen(kb_row_letters(r));
  return 3;
}

static void kb_backspace(Kb *k) {
  size_t n = strlen(k->text);
  if (n) k->text[n - 1] = '\0';
}

/* Close the keyboard and land what was typed on the NAME row. Whether it is
 * DONE or a cancel, the row and the buffer agree afterwards. */
static void kb_close(Game *g, Kb *k) {
  snprintf(g->nw.name, sizeof(g->nw.name), "%s", k->text);
  k->open = false;
}

static void kb_confirm(Game *g, Kb *k) {
  if (k->r < 3) {
    char c = kb_row_letters(k->r)[k->c];
    size_t n = strlen(k->text);
    if (n + 1 < sizeof(k->text)) {
      k->text[n] = c;
      k->text[n + 1] = '\0';
    }
  } else {
    switch (k->c) {
      case 0: { /* SPACE */
        size_t n = strlen(k->text);
        if (n + 1 < sizeof(k->text)) {
          k->text[n] = ' ';
          k->text[n + 1] = '\0';
        }
        break;
      }
      case 1: kb_backspace(k); break;
      default: kb_close(g, k); break; /* DONE */
    }
  }
  sound_play(&g->snd, SFX_SELECT);
}

static void kb_frame(Game *g, Kb *k, const Intent *in) {
  int h = repeat_step(&g->rep_h, in->hold_left, in->hold_right, in->dt);
  if (h) {
    k->c = (k->c + h + kb_row_len(k->r)) % kb_row_len(k->r);
    sound_play(&g->snd, SFX_MENU);
  }
  int v = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
  if (v) {
    k->r = fox_clampi(k->r + v, 0, KB_ROWS - 1);
    k->c = fox_clampi(k->c, 0, kb_row_len(k->r) - 1);
    sound_play(&g->snd, SFX_MENU);
  }
  if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) kb_confirm(g, k);
  if (in->press[ACT_SNEAK] || in->press[ACT_MENU]) kb_close(g, k); /* B / Esc: keep what was typed */
}

static void title_activate(Game *g) {
  switch (g->menu.sel) {
    case 0: /* CONTINUE LAST PLAYED: through the picker, then the newest save */
      g->load_pick[0] = '\0';
      g->model_then_new = false;
      g->model_sel = g->player_species;
      g->state = FOX_MODEL;
      return;
    case 1:
      open_loadw(g);
      return;
    case 2:
      g->state = FOX_NEWWORLD;
      return;
    default:
      settings_open(g, FOX_TITLE);
      return;
  }
}

static void pause_activate(Game *g) {
  switch (g->menu.sel) {
    case 0: g->state = FOX_PLAY; break;
    case 1: do_save(g); break;
    case 2: g->help_open = true; break;
    case 3: settings_open(g, FOX_PAUSE); break;
    default:
      /* QUIT asks where to go: the title screen or straight out of the game. */
      g->confirm_exit = true;
      g->confirm_sel = 0;
      break;
  }
}

/* Returns true when the frame was a menu frame and play should be skipped. */
static bool menu_frame(Game *g, const Intent *in) {
  if (g->status_time > 0.0f) g->status_time -= in->dt;

  if (g->help_open) {
    if (in->press[ACT_HELP] || in->press[ACT_MENU] || in->press[ACT_JUMP] || in->nav_down)
      g->help_open = false; /* any confirm/back closes the overlay */
    return true;
  }

  switch (g->state) {
    case FOX_TITLE: {
      int d = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
      if (d) menu_step(g, d);
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) {
        sound_play(&g->snd, SFX_SELECT);
        title_activate(g);
      }
      if (in->press[ACT_QUIT]) g->want_quit = true;
      return true;
    }

    case FOX_NEWWORLD: {
      if (g->nw_kb.open) {
        kb_frame(g, &g->nw_kb, in);
        return true;
      }
      int d = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
      if (d) nw_step(g, d);
      int h = repeat_step(&g->rep_h, in->hold_left, in->hold_right, in->dt);
      if (h) nw_adjust(g, h);
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) {
        int row = nw_row_at(g, g->nw.row);
        if (row == NW_NAME) {
          /* open the keyboard on top of what is already typed, so reopening
             edits the current name instead of starting blank */
          snprintf(g->nw_kb.text, sizeof(g->nw_kb.text), "%s", g->nw.name);
          g->nw_kb.open = true;
          g->nw_kb.r = 0;
          g->nw_kb.c = 0;
          sound_play(&g->snd, SFX_SELECT);
        } else if (row == NW_CREATE) {
          sound_play(&g->snd, SFX_SELECT);
          /* the form picker sits between world config and the world itself */
          g->model_then_new = true;
          g->load_pick[0] = '\0';
          g->model_sel = g->player_species;
          g->state = FOX_MODEL;
        }
        /* other rows are dialled with left / right; A alone does nothing */
      }
      if (in->press[ACT_SNEAK] || in->press[ACT_MENU]) g->state = FOX_TITLE; /* B / Esc back */
      return true;
    }

    case FOX_MODEL: {
      /* Carousel: left / right only - up / down belong to the row menus. Tap
         steps one form, holding spins through them, and both directions collapse
         to one per frame so dpad and stick together cannot skip a form. */
      int d = repeat_step(&g->rep_h, in->hold_left, in->hold_right, in->dt);
      if (d) {
        /* step through the playable forms only: the fish and the eagle are
           animals you meet, not ones you become */
        int n = g->model_sel;
        do {
          n = (n + d + SPECIES_COUNT) % SPECIES_COUNT;
        } while (!species_playable((Species)n));
        g->model_sel = n;
        sound_play(&g->snd, SFX_SELECT);
      }
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) {
        sound_play(&g->snd, SFX_SELECT);
        g->player_species = (Species)g->model_sel;
        if (g->model_then_new)
          start_new_world(g);
        else if (g->load_pick[0])
          continue_game_path(g, g->load_pick);
        else
          continue_game(g);
      }
      if (in->press[ACT_SNEAK] || in->press[ACT_MENU])
        g->state = g->model_then_new ? FOX_NEWWORLD
                                     : (g->load_pick[0] ? FOX_LOADW : FOX_TITLE);
      return true;
    }

    case FOX_LOADW: {
      /* Rows are the saved worlds plus a BACK row at the bottom. */
      int rows = g_lw_n + 1;
      int d = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
      if (d) {
        g_lw_row = (g_lw_row + d + rows) % rows;
        sound_play(&g->snd, SFX_MENU);
      }
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) {
        sound_play(&g->snd, SFX_SELECT);
        if (g_lw_row < g_lw_n) {
          snprintf(g->load_pick, sizeof(g->load_pick), "%s", g_lw[g_lw_row].path);
          g->model_then_new = false;
          g->model_sel = g->player_species;
          g->state = FOX_MODEL;
        } else {
          g->state = FOX_TITLE;
        }
      }
      if (in->press[ACT_SNEAK] || in->press[ACT_MENU]) g->state = FOX_TITLE;
      return true;
    }

    case FOX_PAUSE: {
      if (g->confirm_exit) {
        if (in->nav_up) g->confirm_sel = 0;
        if (in->nav_down) g->confirm_sel = 1;
        if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) {
          sound_play(&g->snd, SFX_SELECT);
          char msg[96];
          save_write(g, msg, sizeof(msg)); /* leaving the world always saves */
          g->confirm_exit = false;
          if (g->confirm_sel == 0) {
            build_title_menu(g);
            g->state = FOX_TITLE;
          } else {
            g->want_quit = true;
          }
        }
        if (in->press[ACT_SNEAK]) g->confirm_exit = false; /* B backs out */
        return true;
      }
      int d = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
      if (d) menu_step(g, d);
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) {
        sound_play(&g->snd, SFX_SELECT);
        pause_activate(g);
      }
      if (in->press[ACT_HELP]) g->help_open = true;
      if (in->press[ACT_SNEAK]) g->state = FOX_PLAY; /* B resumes like a back button */
      return true;
    }

    case FOX_SETTINGS:
      settings_frame(g, in);
      return true;

    case FOX_INVENTORY:
      inv_frame(g, in);
      return true;

    default:
      return false;
  }
}

/* One place builds the camera, so the voxel the crosshair sits on, the voxel a
 * button breaks and the outline on screen all come off the same ray. */
static void game_camera(Game *g) {
  float aspect = (float)g->screen_w / fox_maxf(1.0f, (float)g->screen_h);
  camera_from_player(&g->cam, player_eye(&g->player), g->player.yaw, g->player.pitch,
                     g->player.third_person, cfg.third_dist, cfg.third_height, &g->world, aspect);
}

void game_frame(Game *g, const Intent *in, float dt) {
  g->elapsed += dt;

  if (menu_frame(g, in)) return;

  if (g->state == FOX_PLAY && in->press[ACT_INVENTORY]) {
    inv_open(g);
    sound_play(&g->snd, SFX_SELECT);
    return;
  }
  if (in->press[ACT_MENU]) {
    build_pause_menu(g);
    g->state = FOX_PAUSE;
    return;
  }
  if (in->press[ACT_QUIT]) {
    /* the quit key takes the same road as the pause menu's QUIT: save and ask */
    build_pause_menu(g);
    g->confirm_exit = true;
    g->confirm_sel = 0;
    g->state = FOX_PAUSE;
    return;
  }
  if (in->press[ACT_HELP]) {
    g->help_open = true;
    return;
  }

  /* periodic autosave while playing (cfg autosave, 0 disables) */
  if (cfg.autosave_sec > 0) {
    g->autosave_t += dt;
    if (g->autosave_t >= (float)cfg.autosave_sec) {
      g->autosave_t = 0.0f;
      char msg[96];
      if (save_write(g, msg, sizeof(msg))) say(g, "AUTOSAVED");
    }
  }

  if (in->press[ACT_VIEW]) sound_play(&g->snd, SFX_VIEW);
  if (in->press[ACT_FLY]) sound_play(&g->snd, SFX_FLY);

  bool grounded_before = g->player.on_ground;
  player_update(&g->player, &g->world, in, dt);
  /* Aiming runs from the camera, not from the fox's eye: in third person the two are
     a few blocks apart and the outline would land beside the crosshair. The ray is
     only lengthened by that gap, so a reach is still an arm's reach from the body. */
  game_camera(g);
  {
    vec3 eye = player_eye(&g->player);
    vec3 dir = m4_dir(g->cam.yaw, g->cam.pitch);
    player_update_target_view(&g->player, &g->world, g->cam.eye, dir,
                              P_REACH + v3len(v3sub(g->cam.eye, eye)));
    if (fox_log_verbose()) {
      /* Once a second, so a log taken off the handheld says what the crosshair holds. */
      static double aim_next = 0.0;
      if (g->elapsed >= aim_next) {
        aim_next = g->elapsed + 1.0;
        fox_log("aim: cam %.2f %.2f %.2f -> %s %d %d %d", g->cam.eye.x, g->cam.eye.y, g->cam.eye.z,
                g->player.has_target ? "voxel" : "nothing", g->player.tx, g->player.ty,
                g->player.tz);
      }
    }
  }
  if (in->press[ACT_JUMP] && grounded_before && !g->player.flying) sound_play(&g->snd, SFX_JUMP);
  body_sounds(g, dt);
  interact(g, in);
  /* The herd reads its two Settings rows straight off the config every frame, so a
   * change on the Settings page shows up on the next step instead of after a load. */
  g->herd.limit = fox_clampi(cfg.animal_limit, ANIMAL_LIMIT_MIN, ANIMAL_POOL);
  g->herd.flee_policy = cfg.animals_flee;
  herd_update(&g->herd, &g->world, &g->player, dt);
  particles_update(&g->fx, &g->world, dt);

  if (cfg.day_night) {
    g->time_of_day += dt / fox_maxf(30.0f, cfg.day_length_sec);
    if (g->time_of_day >= 1.0f) g->time_of_day -= 1.0f;
  }
  sky_update(&g->sky, g->time_of_day, cfg.day_night);

  int vr = fox_maxi(3, cfg.view_dist ? cfg.view_dist / CHUNK_XZ : g->world.spec->view_dist / CHUNK_XZ);
  stream_update(g, 1, 2, vr);

  if (g->status_time > 0.0f) g->status_time -= dt;

  sound_frame(&g->snd, dt);
}

void game_script_break(Game *g) {
  Player *p = &g->player;
  /* The block under the feet, not the one under the crosshair: a headless
   * player spawns above the terrain and spends the shot falling, so the raycast
   * has nothing in reach. Aiming by hand still leaves the interesting part -
   * world_set, the debris and the click - on the ordinary interaction path. */
  p->pitch = -1.15f;
  int bx = (int)floorf(p->pos.x), bz = (int)floorf(p->pos.z);
  int by = -1;
  for (int y = (int)floorf(p->pos.y); y > 0 && y > (int)floorf(p->pos.y) - 32; --y) {
    Block b = world_get(&g->world, bx, y, bz);
    if (b != BLK_AIR && b != BLK_WATER) { by = y; break; }
  }
  if (by < 0) {
    fox_log("fx: no solid block under the player");
    return;
  }
  p->has_target = true;
  p->target = world_get(&g->world, bx, by, bz);
  p->tx = bx; p->ty = by; p->tz = bz;
  p->nx = 0; p->ny = 1; p->nz = 0;
  p->act_cooldown = 0.0f;

  Intent tap;
  memset(&tap, 0, sizeof(tap));
  tap.act[ACT_BREAK] = true;
  interact(g, &tap);
  fox_log("fx: broke %s at %d %d %d, %d chips", k_blocks[p->target].name ? k_blocks[p->target].name : "?",
          bx, by, bz, g->fx.live);
}

/* Open the pause menu's exit question, like the QUIT row does. Only
 * --test-quit uses it, so the confirm dialog can be screenshotted headless. */
void game_script_quit_confirm(Game *g) {
  build_pause_menu(g);
  g->confirm_exit = true;
  g->confirm_sel = 0;
  g->state = FOX_PAUSE;
}

/* Open the NEW WORLD page (and optionally the name keyboard with a typed name)
 * so headless shots can see the reworked menu. Only --test-menu uses it. */
/* Open the form picker for headless shots; --test-model uses it. */
void game_script_model(Game *g) {
  g->model_then_new = false;
  g->model_sel = g->player_species;
  g->state = FOX_MODEL;
}

/* Open the Settings page over the title; only --test-settings uses it. */
void game_script_settings(Game *g) { settings_open(g, FOX_TITLE); }

/* Open the LOAD WORLD page over the title; --test-loadw uses it. */
void game_script_loadw(Game *g) { open_loadw(g); }

/* Open Settings already inside the keybinds sub menu; --test-settings-sub. */
void game_script_settings_sub(Game *g) {
  settings_open(g, FOX_TITLE);
  g->set_sub = true;
  g->set_row = 0;
}

/* Open Settings inside a group page (1 input .. 5 time); --test-settings-page. */
void game_script_settings_page(Game *g, int page) {
  settings_open(g, FOX_TITLE);
  g->set_page = fox_clampi(page, 1, PG_TIME);
  g->set_row = 0;
}

/* Open NEW WORLD on the custom size rows and wind the sides up past the
 * maximum, so a headless shot shows the clamp holding at CUSTOM_SIDE_MAX.
 * Only --test-sides uses it. */
void game_script_nw_sides_max(Game *g) {
  game_script_menu(g, "", false);
  g->nw.preset = WP_CUSTOM;
  g->nw.row = NW_SIDES;
  for (int i = 0; i < 200; ++i) nw_adjust(g, +1);
}

void game_script_menu(Game *g, const char *name, bool kb) {
  g->state = FOX_NEWWORLD;
  g->nw.row = 0;
  if (name) snprintf(g->nw.name, sizeof(g->nw.name), "%s", name);
  g->nw_kb.open = kb;
  snprintf(g->nw_kb.text, sizeof(g->nw_kb.text), "%s", g->nw.name);
  g->nw_kb.r = 0;
  g->nw_kb.c = kb ? 4 : 0;
}

/* -------------------------------------------------------------------- draw */

/* Menu rows share this layout so the title, NEW WORLD and pause screens all
 * look like one system. Rows are centred; the selected row gets a bar behind it
 * and an arrow, which reads clearly at 640x480 without needing a mouse. */
static void draw_menu(Game *g, int centre_y) {
  Hud *h = &g->hud;
  int row_h = 16;
  int top = centre_y - (g->menu.n_items * row_h) / 2;
  for (int i = 0; i < g->menu.n_items; ++i) {
    int y = top + i * row_h;
    const MenuItem *it = &g->menu.item[i];
    float lum = it->enabled ? 1.0f : 0.38f;
    if (i == g->menu.sel && it->enabled) {
      int w = hud_text_width(it->label, 2) + 24;
      hud_rect(h, (g->screen_w - w) / 2, y - 3, w, 17, 0.85f, 0.55f, 0.16f, 0.9f);
      hud_text_centered(h, it->label, y, 2, 1.0f, 1.0f, 1.0f, 1.0f);
    } else {
      hud_text_centered(h, it->label, y, 2, lum, lum, lum, 1.0f);
    }
  }
}

static void draw_title(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.05f, 0.07f, 0.10f, 1.0f);
  /* a horizon band so the screen is not a flat slab */
  hud_rect(h, 0, hh * 2 / 3, w, hh / 3, 0.10f, 0.16f, 0.12f, 1.0f);

  int y = hh / 8;
  hud_text_centered(h, GAME_NAME, y, 5, 0.98f, 0.62f, 0.20f, 1.0f);
  hud_text_centered(h, "a small world for a small fox", y + 44, 1, 0.75f, 0.78f, 0.82f, 1.0f);

  draw_menu(g, hh / 2 + 16);

  char buf[96];
  WorldPreset sp;
  uint32_t sd = 0;
  int ssx = 0, ssz = 0;
  char nm[24] = "";
  if (save_peek(&sp, &sd, &ssx, &ssz, nm, sizeof(nm), NULL, 0)) {
    if (nm[0])
      snprintf(buf, sizeof(buf), "SAVE: %s   %s SEED %u", nm, world_spec(sp)->name, sd);
    else
      snprintf(buf, sizeof(buf), "SAVE: %s SEED %u", world_spec(sp)->name, sd);
  } else {
    snprintf(buf, sizeof(buf), "NO SAVE IN %s", cfg_data_dir());
  }
  hud_text_centered(h, buf, hh - 64, 1, 0.7f, 0.72f, 0.75f, 1.0f);
  hud_text_centered(h, "UP DOWN SELECT   START QUIT", hh - 48, 1, 0.62f, 0.66f, 0.7f, 1.0f);
}

/* The keyboard: letter rows as centred tokens with the cursor token lit,
 * words (SPACE / DEL / DONE) on the last row. Used by the NEW WORLD name
 * field. */
static void draw_keyboard(Game *g, const Kb *k) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.02f, 0.03f, 0.05f, 0.94f);

  char buf[96];
  snprintf(buf, sizeof(buf), "%s_", k->text);
  hud_text_centered(h, buf, hh / 4, 2, 1.0f, 0.85f, 0.5f, 1.0f);

  int gap = 8;
  int top = hh / 2 - 34;
  for (int r = 0; r < KB_ROWS; ++r) {
    int len = kb_row_len(r);
    int tw[KB_COLS];
    int total = gap * (len - 1);
    for (int c = 0; c < len; ++c) {
      char tok[8];
      if (r < 3) {
        tok[0] = kb_row_letters(r)[c];
        tok[1] = '\0';
      } else {
        snprintf(tok, sizeof(tok), "%s", kb_row_words(c));
      }
      tw[c] = hud_text_width(tok, 2);
      total += tw[c];
    }
    int x = (w - total) / 2;
    int y = top + r * 26;
    for (int c = 0; c < len; ++c) {
      char tok[8];
      if (r < 3) {
        tok[0] = kb_row_letters(r)[c];
        tok[1] = '\0';
      } else {
        snprintf(tok, sizeof(tok), "%s", kb_row_words(c));
      }
      if (k->r == r && k->c == c)
        hud_rect(h, x - 4, y - 3, tw[c] + 8, 17, 0.85f, 0.55f, 0.16f, 0.95f);
      hud_text(h, tok, x, y, 2, 1.0f, 1.0f, 1.0f, 1.0f);
      x += tw[c] + gap;
    }
  }
}

static void draw_newworld(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.05f, 0.07f, 0.10f, 1.0f);

  hud_text_centered(h, "NEW WORLD", hh / 10, 3, 0.98f, 0.62f, 0.20f, 1.0f);

  char buf[96];
  int top = hh / 2 - 44;
  for (int i = 0; i < nw_nrows(g); ++i) {
    int y = top + i * 22;
    bool sel = (g->nw.row == i);
    switch (nw_row_at(g, i)) {
      case NW_NAME:
        snprintf(buf, sizeof(buf), "NAME    %s", g->nw.name[0] ? g->nw.name : "- - - -");
        break;
      case NW_SIZE:
        snprintf(buf, sizeof(buf), "SIZE    %s", world_spec(g->nw.preset)->name);
        break;
      case NW_SIDES:
        snprintf(buf, sizeof(buf), "SIDES   %d", g->nw.csx);
        break;
      case NW_CREATE:
        snprintf(buf, sizeof(buf), ">> CREATE WORLD <<");
        break;
      case NW_SEED:
      default:
        snprintf(buf, sizeof(buf), "SEED    %u", g->nw.seed);
        break;
    }
    if (sel) {
      int rw = hud_text_width(buf, 2) + 24;
      hud_rect(h, (w - rw) / 2, y - 3, rw, 17, 0.85f, 0.55f, 0.16f, 0.9f);
    }
    bool hot = (nw_row_at(g, i) == NW_CREATE);
    hud_text_centered(h, buf, y, 2, hot ? 0.55f : 1.0f, hot ? 0.95f : 1.0f,
                      hot ? 0.6f : 1.0f, 1.0f);
  }

  const char *hint;
  switch (nw_row_at(g, g->nw.row)) {
    case NW_NAME:   hint = "A TYPE NAME   B BACK"; break;
    case NW_CREATE: hint = "A CREATE   B BACK"; break;
    default:        hint = "LEFT RIGHT CHANGE   B BACK"; break;
  }
  if (g->nw_kb.open) hint = "D-PAD MOVE   A TYPE   B BACK   START DONE";
  hud_text_centered(h, hint, hh - 48, 1, 0.62f, 0.66f, 0.7f, 1.0f);

  if (g->nw_kb.open) draw_keyboard(g, &g->nw_kb);
}

/* ---------------------------------------------------------------- keybind glyphs
 * The keybind page used to print binding names as words, and a word like "x"
 * asks the player to remember which button it means. A glyph does not: a disc
 * with a letter is a face button, a pill is select or start, a bar a bumper,
 * a cross the dpad, and a framed square is always a keyboard key. The two
 * vocabularies cannot be confused for each other, and the page shows the
 * shape of the button rather than its number in some kernel's table. The HUD
 * draws in rectangles only, so every glyph is a few stacked rects; they batch
 * with the rest of the page into the same two draw calls. */

/* A filled 16px circle as eight 2px rows - at this size the steps read as
 * one curve, and the alternative is an outline the letter cannot sit in. */
static void hud_disc16(Hud *h, int x, int y, float r, float g, float b, float a) {
  static const int w[8] = {8, 12, 14, 16, 16, 14, 12, 8};
  for (int i = 0; i < 8; ++i) hud_rect(h, x + (16 - w[i]) / 2, y + i * 2, w[i], 2, r, g, b, a);
}

/* One pad button as a glyph in the 16x16 box at (x, y). The shape names the
 * family, the letter inside names the button; ids are the logical
 * SDL_GameControllerButton numbers every pad path reports. */
static void hud_pad_glyph(Hud *h, int id, int x, int y) {
  const float lr = 0.88f, lg = 0.9f, lb = 0.93f; /* light glyph fill */
  const float dr = 0.1f, dg = 0.11f, db = 0.13f; /* dark letter on top */
  char letter[2];
  switch (id) {
  case 0:
  case 1:
  case 2:
  case 3: /* A B X Y: disc with the letter in it */
    hud_disc16(h, x, y, lr, lg, lb, 1.0f);
    letter[0] = "ABXY"[id];
    letter[1] = '\0';
    hud_text(h, letter, x + 5, y + 4, 1, dr, dg, db, 1.0f);
    break;
  case 4: /* select: a plain pill */
    hud_rect(h, x, y + 4, 16, 8, lr, lg, lb, 1.0f);
    break;
  case 5: /* guide: a short pill with a notch */
    hud_rect(h, x + 2, y + 5, 12, 6, lr, lg, lb, 1.0f);
    hud_rect(h, x + 6, y + 6, 4, 4, dr, dg, db, 1.0f);
    break;
  case 6: /* start: a pill with a notch in the middle */
    hud_rect(h, x, y + 4, 16, 8, lr, lg, lb, 1.0f);
    hud_rect(h, x + 6, y + 6, 4, 4, dr, dg, db, 1.0f);
    break;
  case 7:
  case 8: /* L3 / R3: disc with the stick number in it */
    hud_disc16(h, x, y, lr, lg, lb, 1.0f);
    hud_text(h, id == 7 ? "L3" : "R3", x + 2, y + 4, 1, dr, dg, db, 1.0f);
    break;
  case 9:
  case 10: /* L1 / R1: a bumper bar with the number under it */
    hud_rect(h, x, y + 1, 16, 6, lr, lg, lb, 1.0f);
    hud_text(h, id == 9 ? "L1" : "R1", x + 2, y + 9, 1, lr, lg, lb, 1.0f);
    break;
  case 11:
  case 12:
  case 13:
  case 14: { /* dpad: a cross with this arm lit */
    hud_rect(h, x + 5, y, 6, 16, 0.5f, 0.52f, 0.55f, 1.0f);
    hud_rect(h, x, y + 5, 16, 6, 0.5f, 0.52f, 0.55f, 1.0f);
    if (id == 11) hud_rect(h, x + 5, y, 6, 7, 1.0f, 1.0f, 1.0f, 1.0f);
    if (id == 12) hud_rect(h, x + 5, y + 9, 6, 7, 1.0f, 1.0f, 1.0f, 1.0f);
    if (id == 13) hud_rect(h, x, y + 5, 7, 6, 1.0f, 1.0f, 1.0f, 1.0f);
    if (id == 14) hud_rect(h, x + 9, y + 5, 7, 6, 1.0f, 1.0f, 1.0f, 1.0f);
    break;
  }
  default:
    hud_text(h, "?", x + 5, y + 4, 1, 0.95f, 0.4f, 0.35f, 1.0f);
    break;
  }
}

/* One keyboard key as a framed square with its label inside. Returns the
 * width drawn, since labels vary ("e" next to "lshift"). */
static int hud_keycap(Hud *h, const char *label, int x, int y) {
  int kw = hud_text_width(label, 1) + 8;
  hud_rect(h, x, y + 1, kw, 14, 0.13f, 0.15f, 0.19f, 1.0f);
  hud_frame_rect(h, x, y + 1, kw, 14, 1, 0.72f, 0.75f, 0.8f, 1.0f);
  hud_text(h, label, x + 4, y + 4, 1, 0.92f, 0.94f, 0.97f, 1.0f);
  return kw;
}

/* What a keybind row shows: the pad glyphs first, then the keyboard keys.
 * The device build has no keyboard at all, so its key bindings stay off the
 * page rather than promise a key that does nothing there. */
enum { BTOK_MAX = 4 };
struct BindTok {
  bool pad;
  int id;         /* pad button id when pad */
  char label[16]; /* key label when not pad */
  int w;          /* width in pixels */
};

static int bind_tokens(const Bind *b, struct BindTok *toks) {
  int nt = 0;
  if (b->btn >= 0 && nt < BTOK_MAX) {
    toks[nt].pad = true;
    toks[nt].id = b->btn;
    toks[nt].label[0] = '\0';
    toks[nt].w = 16;
    ++nt;
  }
  if (b->btn2 >= 0 && b->btn2 != b->btn && nt < BTOK_MAX) {
    toks[nt].pad = true;
    toks[nt].id = b->btn2;
    toks[nt].label[0] = '\0';
    toks[nt].w = 16;
    ++nt;
  }
#ifndef FOX_DEVICE
  if (b->key && nt < BTOK_MAX) {
    key_label(b->key, toks[nt].label, sizeof(toks[nt].label));
    toks[nt].pad = false;
    toks[nt].w = hud_text_width(toks[nt].label, 1) + 8;
    ++nt;
  }
  if (b->key2 && b->key2 != b->key && nt < BTOK_MAX) {
    key_label(b->key2, toks[nt].label, sizeof(toks[nt].label));
    toks[nt].pad = false;
    toks[nt].w = hud_text_width(toks[nt].label, 1) + 8;
    ++nt;
  }
#endif
  return nt;
}

/* Total width of a keybind row: name, gap, then the tokens. */
static int bind_row_width(int action) {
  struct BindTok toks[BTOK_MAX];
  int nt = bind_tokens(&cfg.binds[action], toks);
  int w = hud_text_width(k_set_names[action], 2) + 10;
  if (!nt) return w + hud_text_width("NONE", 2);
  for (int i = 0; i < nt; ++i) w += toks[i].w + (i ? 4 : 0);
  return w;
}

/* One keybind row, centred as a group: the action name, then a glyph per pad
 * binding and a keycap per keyboard binding. */
static void draw_bind_row(Hud *h, int action, int y, int screen_w) {
  struct BindTok toks[BTOK_MAX];
  int nt = bind_tokens(&cfg.binds[action], toks);
  int x = (screen_w - bind_row_width(action)) / 2;
  hud_text(h, k_set_names[action], x, y, 2, 1.0f, 1.0f, 1.0f, 1.0f);
  x += hud_text_width(k_set_names[action], 2) + 10;
  if (nt) {
    for (int i = 0; i < nt; ++i) {
      if (toks[i].pad)
        hud_pad_glyph(h, toks[i].id, x, y);
      else
        hud_keycap(h, toks[i].label, x, y);
      x += toks[i].w + 4;
    }
  } else {
    hud_text(h, "NONE", x, y, 2, 0.45f, 0.48f, 0.52f, 1.0f);
  }
}

/* The Settings page: same row layout as NEW WORLD. The top level is the herd
 * limit, the door into the keybind sub menu and BACK; the sub menu lists the
 * actions with their current bindings, and the captured row asks for the next
 * button or key. */
static void draw_settings(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.05f, 0.07f, 0.10f, 1.0f);

  char title[48];
  if (g->set_sub)
    snprintf(title, sizeof(title), "KEYBINDS");
  else if (g->set_page == PG_MAIN)
    snprintf(title, sizeof(title), "SETTINGS");
  else
    snprintf(title, sizeof(title), "SETTINGS / %s", k_page_names[g->set_page]);
  hud_text_centered(h, title, hh / 10, 3, 0.98f, 0.62f, 0.20f, 1.0f);

  char buf[96];
  int rows = g->set_sub ? SETB_ROWS : k_page_n[g->set_page];
  int top = hh / 2 - (rows * 22) / 2 + 6;
  for (int i = 0; i < rows; ++i) {
    int y = top + i * 22;
    /* Keybind rows draw as name plus glyphs, everything else is a text row.
     * The cursor highlight needs the row's width before the row is drawn, so
     * glyph rows measure first and draw afterwards. */
    bool glyph_row = g->set_sub && i != SETB_BACK && g->set_capture != i;
    if (!glyph_row) {
      if (g->set_sub) {
        if (i == SETB_BACK)
          snprintf(buf, sizeof(buf), "BACK");
        else
          snprintf(buf, sizeof(buf), "%-10s PRESS ANY BUTTON", k_set_names[i]);
      } else {
        const SetRow *r = &k_pages[g->set_page][i];
        if (r->kind == SK_DIAL || r->kind == SK_TOGGLE || r->kind == SK_CYCLE) {
          /* Fixed columns for label and value: the row string must keep the same
           * width whatever the value is, or changing a value re-centres the row
           * and the text staggers sideways - the mistake every option shares, so
           * the fix has to be in the format, not per option. */
          /* 12 is the longest value any option shows, WHEN RUNNING. */
          char val[32];
          opt_fmt(r->opt, val, sizeof(val));
          snprintf(buf, sizeof(buf), "%-13s %-12s", r->label, val);
        } else {
          snprintf(buf, sizeof(buf), "%s", r->label);
        }
      }
    }
    if (i == g->set_row) {
      int rw = (glyph_row ? bind_row_width(i) : hud_text_width(buf, 2)) + 24;
      hud_rect(h, (w - rw) / 2, y - 3, rw, 17, 0.85f, 0.55f, 0.16f, 0.9f);
    }
    if (glyph_row)
      draw_bind_row(h, i, y, w);
    else
      hud_text_centered(h, buf, y, 2, 1.0f, 1.0f, 1.0f, 1.0f);
  }

  const char *hint = g->set_capture >= 0
                         ? "PRESS A BUTTON OR KEY   START CANCELS"
                         : g->set_sub
                             ? "UP DOWN MOVE   A CHOOSE   SELECT UNBINDS   B BACK"
                             : "UP DOWN SELECT   LEFT RIGHT CHANGE   A CHOOSE   B BACK";
  hud_text_centered(h, hint, hh - 48, 1, 0.62f, 0.66f, 0.7f, 1.0f);
}

/* The LOAD WORLD page: saved worlds newest first, BACK at the bottom. The list
 * fits the handheld screen without scrolling; if more than eight worlds are
 * saved, a window keeps the cursor visible. */
static void draw_loadw(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.05f, 0.07f, 0.10f, 1.0f);
  hud_text_centered(h, "LOAD WORLD", hh / 10, 3, 0.98f, 0.62f, 0.20f, 1.0f);

  int rows = g_lw_n + 1;
  const int vis = 8;
  int off = rows > vis ? fox_clampi(g_lw_row - vis / 2, 0, rows - vis) : 0;
  int shown = fox_clampi(rows - off, 0, vis);
  char buf[96];
  int top = hh / 2 - (shown * 22) / 2 + 6;
  for (int i = off; i < off + shown; ++i) {
    int y = top + (i - off) * 22;
    if (i == g_lw_n)
      snprintf(buf, sizeof(buf), "BACK");
    else
      snprintf(buf, sizeof(buf), "%s", g_lw[i].name);
    if (i == g_lw_row) {
      int rw = hud_text_width(buf, 2) + 24;
      hud_rect(h, (w - rw) / 2, y - 3, rw, 17, 0.85f, 0.55f, 0.16f, 0.9f);
    }
    hud_text_centered(h, buf, y, 2, 1.0f, 1.0f, 1.0f, 1.0f);
  }
  hud_text_centered(h, "UP DOWN SELECT   A CHOOSE   B BACK", hh - 48, 1, 0.62f, 0.66f, 0.7f, 1.0f);
}

/* ---------------------------------------------------------------- inventory */
/* The block library screen. The grid is every block except air, in table
 * order, narrowed by a category tab, with the hotbar as one extra cursor row
 * so the cursor can reach both: confirming on a grid cell writes the block
 * into the selected hotbar slot, confirming on a hotbar slot stages it and a
 * second confirm swaps the two. On the pad L1/R1 move the selected hotbar
 * slot and L2/R2 cycle the category tabs. Nothing here needs to know which
 * blocks exist - adding a row to k_blocks grows the grid on its own, and the
 * tab it belongs to comes from its BlockInfo category. */
#define INV_COLS 10
#define INV_CELL 40
#define INV_ROWS 7

static const char *const k_inv_tabs[CAT_COUNT + 1] = {
    "ALL", "NATURE", "COLOR", "WOOD", "STONE", "GLASS", "PLANTS", "LIGHT", "BUILD"};

/* The filtered list: every block except air, in table order, narrowed by the
 * active tab. Frame logic and drawing both read it, so cursor and tiles can
 * never disagree about what is on screen. */
static int inv_fill(const Game *g, int *out) {
  int n = 0;
  for (int b = 1; b < BLK_COUNT; ++b) {
    /* An open door or gate is a state of a placed pair, not an item you hold:
     * the closed one in the grid swings open with R2 (or the place key). */
    if (b == BLK_DOOR_OPEN || b == BLK_GATE_OPEN) continue;
    /* Oriented stair ids are placement states, not items: the base stair in
     * the grid places facing the player, so the variants stay out of the
     * inventory. */
    if (k_blocks[b].hidden) continue;
    if (g->inv_tab > 0 && k_blocks[b].category != (uint8_t)(g->inv_tab - 1)) continue;
    out[n++] = b;
  }
  return n;
}

static int inv_grid_rows(int n) { return (n + INV_COLS - 1) / INV_COLS; }

/* How many columns a cursor row has: tabs, a grid row or the hotbar. */
static int inv_col_max(const Game *g, int row, int n, int grid_rows) {
  if (row == 0) return CAT_COUNT + 1;
  if (row < 1 + grid_rows) return fox_min(INV_COLS, n - (row - 1) * INV_COLS);
  return HOTBAR_SLOTS;
}

static void inv_open(Game *g) {
  g->state = FOX_INVENTORY;
  g->inv_row = 0;
  g->inv_col = 0;
  g->inv_top = 0;
  g->inv_pick = -1;
  g->inv_tab = 0;
}

void game_script_inv(Game *g) { inv_open(g); }

static void inv_frame(Game *g, const Intent *in) {
  if (in->press[ACT_MENU] || in->press[ACT_SNEAK] || in->press[ACT_INVENTORY]) {
    sound_play(&g->snd, SFX_SELECT);
    g->state = FOX_PLAY;
    return;
  }
  int list[BLK_COUNT];
  int n = inv_fill(g, list);
  int grid_rows = inv_grid_rows(n);
  int rows = 1 + grid_rows + 1;

  /* L1 / R1 step the selected hotbar slot, L2 / R2 cycle the category tabs */
  if (in->press[ACT_PLACE]) {
    g->player.sel = (g->player.sel + HOTBAR_SLOTS - 1) % HOTBAR_SLOTS;
    sound_play(&g->snd, SFX_SELECT);
    say(g, "SLOT %d", g->player.sel + 1);
  }
  if (in->press[ACT_BREAK]) {
    g->player.sel = (g->player.sel + 1) % HOTBAR_SLOTS;
    sound_play(&g->snd, SFX_SELECT);
    say(g, "SLOT %d", g->player.sel + 1);
  }
  if (in->trig_l_press) {
    g->inv_tab = (g->inv_tab + CAT_COUNT) % (CAT_COUNT + 1);
    g->inv_top = 0;
    sound_play(&g->snd, SFX_MENU);
  }
  if (in->trig_r_press) {
    g->inv_tab = (g->inv_tab + 1) % (CAT_COUNT + 1);
    g->inv_top = 0;
    sound_play(&g->snd, SFX_MENU);
  }

  if (in->hotbar_pick >= 0) {
    g->player.sel = in->hotbar_pick;
    g->inv_pick = -1;
    sound_play(&g->snd, SFX_SELECT);
    say(g, "SLOT %d", g->player.sel + 1);
  }
  int d = repeat_step(&g->rep_v, in->hold_up, in->hold_down, in->dt);
  if (d) {
    g->inv_row = fox_clampi(g->inv_row + d, 0, rows - 1);
    g->inv_col = fox_clampi(g->inv_col, 0, inv_col_max(g, g->inv_row, n, grid_rows) - 1);
  }
  /* Left / right only ever walk a grid row. The category tabs belong to the
   * L2 / R2 triggers alone ([ and ] on a keyboard), so the dpad or the stick
   * can never change the tab by accident. */
  int h = repeat_step(&g->rep_h, in->hold_left, in->hold_right, in->dt);
  if (h && g->inv_row > 0) {
    g->inv_col = fox_clampi(g->inv_col + h, 0, inv_col_max(g, g->inv_row, n, grid_rows) - 1);
  }
  /* keep the grid cursor inside the visible window */
  if (g->inv_row >= 1 && g->inv_row < 1 + grid_rows) {
    int gr = g->inv_row - 1;
    if (gr < g->inv_top) g->inv_top = gr;
    if (gr >= g->inv_top + INV_ROWS) g->inv_top = gr - INV_ROWS + 1;
    g->inv_top = fox_clampi(g->inv_top, 0, fox_maxi(0, grid_rows - INV_ROWS));
  }

  if (in->press[ACT_JUMP]) {
    if (g->inv_row >= 1 && g->inv_row < 1 + grid_rows) {
      int idx = (g->inv_row - 1) * INV_COLS + g->inv_col;
      if (idx < n) {
        g->player.hotbar[g->player.sel] = list[idx];
        sound_play(&g->snd, SFX_SELECT);
        say(g, "%s -> SLOT %d", k_blocks[list[idx]].name, g->player.sel + 1);
      }
    } else if (g->inv_row >= 1 + grid_rows) {
      int slot = g->inv_col;
      if (slot >= HOTBAR_SLOTS) return;
      if (g->inv_pick < 0) {
        g->inv_pick = slot;
        sound_play(&g->snd, SFX_SELECT);
        say(g, "SLOT %d STAGED - CONFIRM ANOTHER TO SWAP", slot + 1);
      } else if (g->inv_pick == slot) {
        g->inv_pick = -1;
        say(g, "SWAP CANCELLED");
      } else {
        int t = g->player.hotbar[g->inv_pick];
        g->player.hotbar[g->inv_pick] = g->player.hotbar[slot];
        g->player.hotbar[slot] = t;
        g->inv_pick = -1;
        sound_play(&g->snd, SFX_SELECT);
        say(g, "SLOTS SWAPPED");
      }
    }
  }
}

/* Inventory and hotbar icons. Showing only the top face made every shape
 * read as the same flat square, so draw a silhouette that hints at the
 * world form instead, cutting matching windows out of the material tile so
 * the texture stays continuous across the pieces. */
static void inv_draw_icon(Hud *h, Block b, int x, int y, int s) {
  const BlockInfo *bi = &k_blocks[b];
  int t = bi->tile[FACE_YP];
  int h2 = s / 2, h3 = s / 3, h4 = s / 4, h6 = s / 6;
  switch (bi->shape) {
  case SHAPE_SLAB: /* half a block sitting on the floor */
    hud_tile_sub(h, t, 0, 16, 32, 16, x, y + h2, s, s - h2, 1.0f);
    hud_rect(h, x, y + h2, s, 1, 1.0f, 1.0f, 1.0f, 0.20f);
    break;
  case SHAPE_STAIR: /* side profile: bottom half plus the raised half */
    hud_tile_sub(h, t, 0, 16, 32, 16, x, y + h2, s, s - h2, 1.0f);
    hud_tile_sub(h, t, 0, 0, 16, 16, x, y, h2, h2, 1.0f);
    hud_rect(h, x + h2, y + h2, s - h2, 1, 1.0f, 1.0f, 1.0f, 0.25f);
    break;
  case SHAPE_CROSS: /* a tuft: the tile shrunk to the middle */
    hud_tile_sub(h, t, 0, 0, 32, 32, x + h6, y + h6, s - 2 * h6, s - 2 * h6, 1.0f);
    break;
  case SHAPE_TORCH: /* slim body with the flame on top */
    hud_tile_sub(h, t, 12, 0, 8, 32, x + h3, y, s - 2 * h3, s, 1.0f);
    break;
  case SHAPE_PANE: /* a thin plate seen edge on */
    hud_tile_sub(h, t, 10, 0, 12, 32, x + h4, y, s - 2 * h4, s, 1.0f);
    break;
  case SHAPE_FENCE: /* centre post with two rails */
    hud_tile_sub(h, t, 12, 0, 8, 32, x + h3, y, s - 2 * h3, s, 1.0f);
    hud_tile_sub(h, t, 0, 10, 32, 6, x, y + s / 4, s, 2, 1.0f);
    hud_tile_sub(h, t, 0, 20, 32, 6, x, y + s / 2, s, 2, 1.0f);
    break;
  case SHAPE_GATE: /* post, one rail and a latch */
    hud_tile_sub(h, t, 12, 0, 8, 32, x + h3, y, s - 2 * h3, s, 1.0f);
    hud_tile_sub(h, t, 0, 14, 32, 6, x, y + s / 3, s, 2, 1.0f);
    hud_rect(h, x + s - 3, y + s / 3, 2, 2, 0.95f, 0.85f, 0.45f, 1.0f);
    break;
  case SHAPE_VINE: /* hangs down from its support */
    hud_tile_sub(h, t, 10, 0, 12, 32, x + h3, y, s - 2 * h3, (s * 3) / 4, 1.0f);
    break;
  case SHAPE_POT: /* small box resting on the ground */
    hud_tile_sub(h, t, 0, 16, 32, 16, x + h4, y + h2, h2, h2, 1.0f);
    break;
  case SHAPE_WALL: /* narrow shaft with a cap */
    hud_tile_sub(h, t, 0, 10, 32, 22, x, y + s / 3, s, s - s / 3, 1.0f);
    hud_rect(h, x, y + s / 3, s, 2, 1.0f, 1.0f, 1.0f, 0.15f);
    break;
  case SHAPE_PILLAR: /* column: shaft full height, half the width */
    hud_tile_sub(h, t, 8, 0, 16, 32, x + h4, y, h2, s, 1.0f);
    break;
  case SHAPE_DOOR: /* tall leaf with a knob */
    hud_tile_sub(h, t, 0, 0, 32, 32, x + h6, y, s - 2 * h6, s, 1.0f);
    hud_rect(h, x + (s * 3) / 5, y + (s * 3) / 5, 2, 2, 0.95f, 0.85f, 0.45f, 1.0f);
    break;
  case SHAPE_CARPET: /* a rug on the floor */
    hud_tile_sub(h, t, 0, 24, 32, 8, x, y + (s * 3) / 4, s, s - (s * 3) / 4, 1.0f);
    break;
  case SHAPE_FULL:
  default:
    hud_tile(h, t, x, y, s, s, 1.0f);
    break;
  case SHAPE_LAMP:
    /* The three lights get different silhouettes: the standing lantern is
     * the cage tile as-is, the hanging one carries its own centred-cage
     * tile, and the street lamp is drawn as head-on-pole like the rig. */
    if (b == BLK_STREET_LAMP) {
      hud_tile_sub(h, t, 8, 8, 16, 16, x + s / 6, y, (s * 2) / 3, (s * 2) / 5, 1.0f);
      hud_tile(h, TL_IRON, x + s / 2 - 1, y + (s * 2) / 5, 2, s - (s * 2) / 5, 1.0f);
    } else {
      hud_tile(h, t, x, y, s, s, 1.0f);
    }
    break;
  }
}

static void draw_inv(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.0f, 0.0f, 0.0f, 0.78f);

  int list[BLK_COUNT];
  int n = inv_fill(g, list);
  int grid_rows = inv_grid_rows(n);
  int rows = 1 + grid_rows + 1;
  /* the list can shrink under the cursor (tab changed): pull it in */
  g->inv_row = fox_clampi(g->inv_row, 0, rows - 1);
  g->inv_col = fox_clampi(g->inv_col, 0, inv_col_max(g, g->inv_row, n, grid_rows) - 1);

  int gw = INV_COLS * INV_CELL;
  int x0 = (w - gw) / 2;
  int panel_h = 16 + 18 + INV_ROWS * INV_CELL + 12 + INV_CELL + 16 + 12;
  int py = (hh - panel_h) / 2;
  hud_rect(h, x0 - 12, py, gw + 24, panel_h, 0.10f, 0.11f, 0.14f, 0.95f);
  hud_frame_rect(h, x0 - 12, py, gw + 24, panel_h, 2, 0.35f, 0.33f, 0.40f, 1.0f);
  hud_text_centered(h, "INVENTORY", py + 14, 2, 0.98f, 0.62f, 0.20f, 1.0f);

  /* tab row: left / right picks the category */
  int ty = py + 34;
  int tx = x0;
  for (int t = 0; t <= CAT_COUNT; ++t) {
    const char *lb = k_inv_tabs[t];
    int tw = hud_text_width(lb, 1) + 10;
    if (t == g->inv_tab)
      hud_rect(h, tx, ty - 3, tw, 17, 0.85f, 0.55f, 0.16f, 0.95f);
    hud_text(h, lb, tx + 5, ty, 1, t == g->inv_tab ? 1.0f : 0.75f, t == g->inv_tab ? 1.0f : 0.78f,
             t == g->inv_tab ? 1.0f : 0.82f, 1.0f);
    if (g->inv_row == 0 && g->inv_col == t)
      hud_frame_rect(h, tx, ty - 3, tw, 17, 1, 0.6f, 0.9f, 1.0f, 1.0f);
    tx += tw + 4;
  }

  /* page indicator sits beside the title; the grid starts right under the tabs */
  if (grid_rows > INV_ROWS) {
    char pg[48];
    snprintf(pg, sizeof(pg), "%d-%d/%d", g->inv_top + 1, fox_min(g->inv_top + INV_ROWS, grid_rows),
             grid_rows);
    hud_text(h, pg, x0 + gw - 46, py + 14, 1, 0.7f, 0.72f, 0.78f, 1.0f);
  }

  int gy = py + 52;
  for (int r = 0; r < INV_ROWS; ++r) {
    int gr = g->inv_top + r;
    if (gr >= grid_rows) break;
    for (int c = 0; c < fox_min(INV_COLS, n - gr * INV_COLS); ++c) {
      int idx = gr * INV_COLS + c;
      if (idx >= n) continue;
      int x = x0 + c * INV_CELL, y = gy + r * INV_CELL;
      hud_rect(h, x + 1, y + 1, INV_CELL - 2, INV_CELL - 2, 0.18f, 0.17f, 0.20f, 0.92f);
      inv_draw_icon(h, (Block)list[idx], x + 5, y + 5, INV_CELL - 10);
      if (g->inv_row == gr + 1 && g->inv_col == c)
        hud_frame_rect(h, x + 1, y + 1, INV_CELL - 2, INV_CELL - 2, 2, 1.0f, 0.85f, 0.45f, 1.0f);
    }
  }

  /* hotbar row: same slots the HUD draws, plus the staged-swap marker */
  int hy = gy + INV_ROWS * INV_CELL + 12;
  int slot = INV_CELL - 4, gap = 4;
  int total = HOTBAR_SLOTS * slot + (HOTBAR_SLOTS - 1) * gap;
  int hx = (w - total) / 2;
  for (int i = 0; i < HOTBAR_SLOTS; ++i) {
    int x = hx + i * (slot + gap);
    Block b = (Block)g->player.hotbar[i];
    hud_rect(h, x, hy, slot, slot, 0.18f, 0.17f, 0.20f, 0.92f);
    if (b != BLK_AIR) inv_draw_icon(h, b, x + 3, hy + 3, slot - 6);
    if (i == g->player.sel)
      hud_frame_rect(h, x - 2, hy - 2, slot + 4, slot + 4, 2, 1.0f, 0.85f, 0.45f, 1.0f);
    if (i == g->inv_pick)
      hud_frame_rect(h, x + 2, hy + 2, slot - 4, slot - 4, 2, 1.0f, 1.0f, 1.0f, 1.0f);
    if (g->inv_row == rows - 1 && g->inv_col == i)
      hud_frame_rect(h, x - 4, hy - 4, slot + 8, slot + 8, 2, 0.6f, 0.9f, 1.0f, 1.0f);
  }

  /* name of the cell under the cursor, so the grid is readable at a glance */
  char nm[48];
  nm[0] = '\0';
  if (g->inv_row >= 1 && g->inv_row < 1 + grid_rows) {
    int idx = (g->inv_row - 1) * INV_COLS + g->inv_col;
    if (idx < n) snprintf(nm, sizeof(nm), "%s", k_blocks[list[idx]].name);
  }
  if (nm[0]) hud_text_centered(h, nm, hy + slot + 4, 1, 1.0f, 0.92f, 0.7f, 0.95f);
  hud_text_centered(h, "DPAD MOVE   A ASSIGN / SWAP   L1 R1 SLOT   L2 R2 TAB   B CLOSE", hh - 24,
                    1, 0.62f, 0.66f, 0.7f, 1.0f);
}

static void draw_help(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.0f, 0.0f, 0.0f, 0.72f);

  /* two columns of bindings, kept above the hotbar line (which sits near
   * hh-36) so nothing overlaps on a 480 tall panel */
  int top = fox_maxi(14, hh / 2 - 96);
  int col_w = w / 2;
  hud_text_centered(h, "CONTROLS", top, 2, 0.98f, 0.62f, 0.20f, 1.0f);

  static const char *kLeft[] = {"WASD   MOVE", "MOUSE  LOOK", "SPACE  JUMP / UP",
                                "SHIFT  SNEAK, TOGGLES", "E      BREAK", "Q      PLACE",
                                "TAB    MOUSE"};
  static const char *kRight[] = {"F      FLY", "C      VIEW", "Z V    BLOCKS",
                                 "I      INVENTORY", "ESC    MENU", "H      HELP",
                                 "1-0    HOTBAR SLOTS"};
  int ly = top + 24;
  for (unsigned i = 0; i < sizeof(kLeft) / sizeof(kLeft[0]); ++i) {
    hud_text(h, kLeft[i], 24, ly + (int)i * 12, 1, 0.9f, 0.92f, 0.95f, 1.0f);
    hud_text(h, kRight[i], 24 + col_w, ly + (int)i * 12, 1, 0.9f, 0.92f, 0.95f, 1.0f);
  }

  int py = ly + 7 * 12 + 14;
  hud_text_centered(h, "PAD: L STICK MOVE   R STICK LOOK", py, 1, 0.8f, 0.85f, 0.88f, 1.0f);
  hud_text_centered(h, "A JUMP / UP   B SNEAK, TOGGLES / DOWN", py + 12, 1, 0.8f, 0.85f, 0.88f,
                    1.0f);
  /* The action line names whatever the player has bound right now, not the
   * defaults: after a rebind the help screen must not keep telling the old
   * story, and on a handheld whose labels run against its kernel numbers the
   * only honest names are the live ones. */
  static const Action k_face_acts[5] = {ACT_PLACE, ACT_BREAK, ACT_FLY, ACT_VIEW, ACT_INVENTORY};
  static const char *k_face_words[5] = {"PLACE", "BREAK", "FLY", "VIEW", "INVENTORY"};
  char face[160], word[16];
  face[0] = '\0';
  for (int i = 0; i < 5; ++i) {
    snprintf(word, sizeof(word), "%s", button_name(cfg.binds[k_face_acts[i]].btn));
    for (char *p = word; *p; ++p)
      if (*p >= 'a' && *p <= 'z') *p -= 32;
    size_t used = strlen(face);
    snprintf(face + used, sizeof(face) - used, "%s%s %s", i ? "   " : "", word, k_face_words[i]);
  }
  hud_text_centered(h, face, py + 24, 1, 0.8f, 0.85f, 0.88f, 1.0f);
  hud_text_centered(h, "L2 PICK   R2 USE DOORS / GATES", py + 36, 1, 0.8f, 0.85f, 0.88f, 1.0f);
  hud_text_centered(h, "DPAD BLOCKS   L3 HELP   START MENU", py + 48, 1, 0.8f, 0.85f, 0.88f,
                    1.0f);

  hud_text_centered(h, "H OR B CLOSES", hh - 78, 1, 0.62f, 0.66f, 0.7f, 1.0f);
}

/* The form picker. Both NEW WORLD and CONTINUE pass through it, so a player
 * can wear a new form on every load; the choice lives only in the session,
 * never in the save. Every form keeps the same camera and eye height - only
 * the rig it draws changes. The selected form turns on a turntable (see
 * model_preview) so the page shows what is being picked, not just its name. */
static void draw_model(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_text_centered(h, "CHOOSE YOUR FORM", hh / 8, 3, 0.98f, 0.62f, 0.20f, 1.0f);

  char buf[48];
  snprintf(buf, sizeof(buf), "<  %s  >", species_name((Species)g->model_sel));
  int bw = hud_text_width(buf, 2) + 24;
  int y = hh - 96;
  hud_rect(h, (w - bw) / 2, y - 3, bw, 17, 0.85f, 0.55f, 0.16f, 0.9f);
  hud_text_centered(h, buf, y, 2, 1.0f, 1.0f, 1.0f, 1.0f);
  hud_text_centered(h, "LEFT RIGHT CHOOSE   A SELECT   B BACK", hh - 48, 1, 0.62f, 0.66f, 0.7f,
                    1.0f);
}

/* Turntable preview drawn under the picker overlay: the selected rig spins
 * slowly on the spot so the carousel shows its shape from every side. */
static void model_preview(Game *g) {
  BoxInst tmp[RIG_MAX_BOXES];
  int nb = rig_animal(tmp, RIG_MAX_BOXES, (Species)g->model_sel, v3(0, 0, 0), g->elapsed * 0.8f,
                      0.0f, 0.0f, 0.0f, 1.0f);
  renderer_boxes_reset(&g->rend);
  for (int i = 0; i < nb; ++i) renderer_box(&g->rend, &tmp[i]);

  vec3 eye = v3(0, 1.7f, 4.2f), focus = v3(0, 0.7f, 0);
  vec3 d = v3sub(focus, eye);
  float horiz = sqrtf(d.x * d.x + d.z * d.z);
  mat4 proj, view, vp;
  m4_perspective(&proj, 60.0f * 0.0174532924f,
                 (float)g->screen_w / fox_maxf(1.0f, (float)g->screen_h), 0.1f, 60.0f);
  m4_view(&view, eye, 0.0f, atan2f(d.y, horiz));
  m4_mul(&vp, &proj, &view);
  g->draws_last_frame = renderer_draw_boxes(&g->rend, &vp, &eye, &g->sky);
}

static void draw_pause(Game *g) {
  Hud *h = &g->hud;
  hud_rect(h, 0, 0, g->screen_w, g->screen_h, 0.0f, 0.0f, 0.0f, 0.6f);
  if (g->confirm_exit) {
    hud_text_centered(h, "LEAVE THE WORLD?", g->screen_h / 4, 3, 0.98f, 0.62f, 0.20f, 1.0f);
    static const char *opts[2] = {"RETURN TO MENU", "CLOSE GAME"};
    int y = g->screen_h / 2 - 4;
    for (int i = 0; i < 2; ++i) {
      bool sel = (g->confirm_sel == i);
      float lum = sel ? 1.0f : 0.45f;
      if (sel) {
        int w = hud_text_width(opts[i], 2) + 24;
        hud_rect(h, (g->screen_w - w) / 2, y + i * 20 - 3, w, 17, 0.85f, 0.55f, 0.16f, 0.9f);
      }
      hud_text_centered(h, opts[i], y + i * 20, 2, lum, lum, lum, 1.0f);
    }
    hud_text_centered(h, "PROGRESS IS SAVED   A CONFIRM   B BACK", g->screen_h - 44, 1, 0.62f,
                      0.66f, 0.7f, 1.0f);
    return;
  }
  hud_text_centered(h, "PAUSED", g->screen_h / 4, 3, 0.98f, 0.62f, 0.20f, 1.0f);
  draw_menu(g, g->screen_h / 2 + 6);
  hud_text_centered(h, "UP DOWN SELECT   A CONFIRM   B RESUME", g->screen_h - 44, 1, 0.62f, 0.66f,
                    0.7f, 1.0f);
}

/* Tiny pixel icons for the HUD corner badges: '#' is a lit pixel. */
static void hud_icon(Hud *h, int x, int y, int px, const char *const *rows, float r, float g,
                     float b, float a) {
  for (int ry = 0; rows[ry]; ++ry) {
    int len = (int)strlen(rows[ry]);
    for (int rx = 0; rx < len; ++rx)
      if (rows[ry][rx] == '#') hud_rect(h, x + rx * px, y + ry * px, px, px, r, g, b, a);
  }
}

static const char *k_icon_wing[] = {".......##", ".....####", "..########", ".#########", "####.....", "##.......",
                                    NULL};
static const char *k_icon_crouch[] = {"..#..", "..#..", "#####", ".###.", "..#..", NULL};

static void draw_hud(Game *g) {
  Hud *h = &g->hud;
  if (g->state == FOX_TITLE || g->state == FOX_NEWWORLD || g->state == FOX_MODEL ||
      g->state == FOX_SETTINGS || g->state == FOX_LOADW || g->state == FOX_LOAD) {
    hud_begin(h, &g->rend, g->screen_w, g->screen_h);
    if (g->state == FOX_TITLE) draw_title(g);
    else if (g->state == FOX_NEWWORLD) draw_newworld(g);
    else if (g->state == FOX_MODEL) draw_model(g);
    else if (g->state == FOX_SETTINGS) draw_settings(g);
    else if (g->state == FOX_LOADW) draw_loadw(g);
    else hud_text_centered(h, "LOADING...", g->screen_h / 2, 2, 0.9f, 0.9f, 0.9f, 1.0f);
    if (g->help_open) draw_help(g);
    hud_end(h);
    return;
  }
  hud_begin(h, &g->rend, g->screen_w, g->screen_h);

  bool inv = (g->state == FOX_INVENTORY);

  /* crosshair */
  if (!inv) {
    int cx = g->screen_w / 2, cy = g->screen_h / 2;
    hud_rect(h, cx - 5, cy, 11, 1, 1.0f, 1.0f, 1.0f, 0.75f);
    hud_rect(h, cx, cy - 5, 1, 11, 1.0f, 1.0f, 1.0f, 0.75f);
  }

  char buf[128];
  snprintf(buf, sizeof(buf), "%d FPS  %d DRAW", g->fps, g->draws_last_frame);
  hud_text_shadow(h, buf, 6, 6, 1, 0.95f, 0.95f, 0.95f, 0.9f);

  snprintf(buf, sizeof(buf), "X %d  Y %d  Z %d", (int)g->player.pos.x, (int)g->player.pos.y,
           (int)g->player.pos.z);
  hud_text_shadow(h, buf, 6, 16, 1, 0.85f, 0.9f, 0.85f, 0.85f);

  int hours = (int)(g->time_of_day * 24.0f);
  int mins = (int)(fmodf(g->time_of_day * 24.0f, 1.0f) * 60.0f);
  /* Flight and crouch no longer eat a line of text: a wing and a crouched
   * figure sit in the top-right corner instead, which keeps the clock line
   * short and the state visible at a glance. */
  snprintf(buf, sizeof(buf), "%02d:%02d  %s", hours, mins,
           g->player.third_person ? "3RD" : "1ST");
  hud_text_shadow(h, buf, 6, 26, 1, 0.85f, 0.9f, 0.85f, 0.85f);

  int ix = g->screen_w - 22;
  if (g->player.flying) hud_icon(h, ix, 6, 2, k_icon_wing, 0.95f, 0.95f, 1.0f, 0.9f);
  if (g->player.sneak) hud_icon(h, ix + 2, 6 + (g->player.flying ? 14 : 0), 2, k_icon_crouch,
                                0.9f, 0.95f, 0.9f, 0.9f);

  snprintf(buf, sizeof(buf), "%d ANIMALS", herd_live(&g->herd));
  hud_text_shadow(h, buf, 6, 36, 1, 0.85f, 0.9f, 0.85f, 0.85f);

  /* hotbar */
  int slot = 26, gap = 3;
  int total = HOTBAR_SLOTS * slot + (HOTBAR_SLOTS - 1) * gap;
  int x0 = (g->screen_w - total) / 2;
  int y0 = g->screen_h - slot - 10;
  if (!inv) { /* the inventory screen draws its own hotbar row */
    hud_rect(h, x0 - 4, y0 - 4, total + 8, slot + 8, 0.0f, 0.0f, 0.0f, 0.42f);
    for (int i = 0; i < HOTBAR_SLOTS; ++i) {
      int x = x0 + i * (slot + gap);
      Block b = (Block)g->player.hotbar[i];
      hud_rect(h, x, y0, slot, slot, 0.18f, 0.17f, 0.20f, 0.92f);
      if (b != BLK_AIR) inv_draw_icon(h, b, x + 3, y0 + 3, slot - 6);
      if (i == g->player.sel) hud_frame_rect(h, x - 2, y0 - 2, slot + 4, slot + 4, 2, 1.0f, 0.85f, 0.45f, 1.0f);
    }
    if (g->player.hotbar[g->player.sel] != BLK_AIR) {
      hud_text_centered(h, k_blocks[(Block)g->player.hotbar[g->player.sel]].name, y0 - 14, 1, 1.0f,
                        0.92f, 0.7f, 0.95f);
    }
  }

  if (g->status_time > 0.0f) {
    hud_text_centered(h, g->status, y0 - 30, 1, fox_clampf(0.4f + g->status_time, 0.0f, 1.0f),
                      fox_clampf(0.4f + g->status_time, 0.0f, 1.0f), fox_clampf(0.4f + g->status_time, 0.0f, 1.0f),
                      fox_clampf(g->status_time, 0.0f, 1.0f));
  }

  if (inv) draw_inv(g);
  if (g->state == FOX_PAUSE) draw_pause(g);
  if (g->help_open) draw_help(g);
  hud_end(h);
}

void game_draw(Game *g) {
  if (g->state == FOX_TITLE || g->state == FOX_NEWWORLD || g->state == FOX_MODEL ||
      g->state == FOX_SETTINGS || g->state == FOX_LOADW) {
    /* No terrain yet: the menu is drawn over a flat clear, one draw call.
       The picker adds a turntable preview between clear and overlay. */
    glClearColor(0.05f, 0.07f, 0.10f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    g->draws_last_frame = 0;
    if (g->state == FOX_MODEL) model_preview(g);
    draw_hud(g);
    return;
  }

  Camera cam;
  game_camera(g);
  cam = g->cam;

  /* When the eye itself is under water the whole view shifts to a murky blue, so the
     player knows at a glance they are submerged even when the surface is behind them
     and nothing else in frame says water. The fog carries it into the distance and a
     translucent wash lays it over everything close. */
  bool submerged = world_get(&g->world, (int)floorf(cam.eye.x), (int)floorf(cam.eye.y),
                             (int)floorf(cam.eye.z)) == BLK_WATER;
  Sky sky = g->sky;
  if (submerged) {
    sky.fog_color = v3(0.05f, 0.20f, 0.38f);
    if (sky.fog_density < 0.045f) sky.fog_density = 0.045f;
  }

  const vec3 *fc = &sky.fog_color;
  glClearColor(fc->x, fc->y, fc->z, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  mat4 proj, view, vp;
  m4_perspective(&proj, cam.fov_deg * 0.0174532924f, cam.aspect, cam.near_p, cam.far_p);
  m4_view(&view, cam.eye, cam.yaw, cam.pitch);
  m4_mul(&vp, &proj, &view);

  g->draws_last_frame = renderer_draw_world(&g->rend, &g->world, &cam, &sky);

  /* creatures: the fox herself plus whatever is wandering nearby. They are
   * simulated on a fixed step, so render them between the last two states. */
  renderer_boxes_reset(&g->rend);
  BoxInst tmp[RIG_MAX_BOXES];
  if (g->player.third_person) {
    /* A rig tips its head up on a positive pitch, which is the same sign the
     * camera uses. It used to be passed negated, so looking at the sky made the
     * fox study the ground. It is also clamped: the eye may look straight up, a
     * neck may not. */
    int nb = rig_animal(tmp, RIG_MAX_BOXES, g->player_species, g->player.pos, g->player.body_yaw,
                        g->player.walk_phase, g->player.speed01,
                        fox_clampf(g->player.pitch, -0.7f, 0.7f),
                        g->player.sneak ? 0.92f : 1.0f);
    for (int i = 0; i < nb; ++i) renderer_box(&g->rend, &tmp[i]);
  }
  herd_submit(&g->herd, &g->world, &g->rend, g->sim_alpha);
  int chips = particles_submit(&g->fx, &g->rend);

  int box_calls = renderer_draw_boxes(&g->rend, &vp, &cam.eye, &sky);
  if (fox_log_verbose())
    fox_log("boxes: %d animals, %d chips, %d calls", herd_live(&g->herd), chips, box_calls);
  g->draws_last_frame += box_calls;

  /* The outline is skipped for a voxel the camera is standing in. Two of its
     twelve edges then straddle the eye and interpolate into a long spike across
     the screen, and a block you are inside of is not worth marking anyway.
     Water is skipped too: the crosshair rests on a lake surface all the time
     and an outline there marks nothing the fox can dig. */
  if (g->player.has_target && g->state == FOX_PLAY && g->player.target != BLK_WATER) {
    /* The eye that matters is the camera's: in third person it is a few blocks
       behind the fox, and that is the end the edges straddle. */
    vec3 eye = cam.eye;
    float dx = (float)g->player.tx + 0.5f - eye.x;
    float dy = (float)g->player.ty + 0.5f - eye.y;
    float dz = (float)g->player.tz + 0.5f - eye.z;
    if (dx * dx + dy * dy + dz * dz > 1.44f) {
      /* One outline frame per box the shape is drawn from, so a slab, a
         fence or a lantern gets an outline that fits it. */
      static float hbounds[SHAPE_BOUNDS_MAX][6];
      int hn = world_shape_bounds(&g->world, g->player.tx, g->player.ty, g->player.tz,
                                  g->player.target, hbounds);
      renderer_draw_highlight(&g->rend, &vp, &cam.eye, &sky, g->player.tx, g->player.ty,
                              g->player.tz, &hbounds[0][0], hn);
    }
  }

  /* The wash goes under the HUD so the clock and hotbar stay crisp above it. */
  if (submerged) {
    Hud *h = &g->hud;
    hud_begin(h, &g->rend, g->screen_w, g->screen_h);
    hud_rect(h, 0, 0, g->screen_w, g->screen_h, 0.10f, 0.35f, 0.62f, 0.28f);
    hud_end(h);
  }

  draw_hud(g);
}
