#include "game.h"
#include "animals.h"
#include "atlas.h"
#include "cfg.h"
#include "font.h"
#include "input.h"
#include "rigs.h"
#include "save.h"
#include "util.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOAD_RADIUS 3

static void say(Game *g, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g->status, sizeof(g->status), fmt, ap);
  va_end(ap);
  g->status_time = 3.0f;
}

/* ------------------------------------------------------------------ menus */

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
static void build_title_menu(Game *g) {
  bool have = save_exists();
  menu_reset(&g->menu);
  menu_add(g, "NEW WORLD", true);
  /* With a save on disk the cursor lands on CONTINUE: that is what a player who
   * already has a world came back for. Without one it stays on NEW WORLD. */
  menu_add(g, "CONTINUE", have);
  g->menu.sel = have ? 1 : 0;
}

static void build_pause_menu(Game *g) {
  menu_reset(&g->menu);
  menu_add(g, "RESUME", true);
  menu_add(g, "SAVE", true);
  menu_add(g, "HELP", true);
  menu_add(g, "QUIT", true);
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
  fox_log("new world: %s seed %u", world_spec(g->nw.preset)->name, seed);
  game_enter_world(g);
}

static void continue_game(Game *g) {
  SaveGame *sg = (SaveGame *)malloc(save_game_size());
  char msg[96];
  if (!sg) {
    say(g, "LOAD FAILED: OUT OF MEMORY");
    return;
  }
  WorldPreset preset = cfg.preset;
  uint32_t seed = cfg.seed;
  if (!save_peek(&preset, &seed, msg, sizeof(msg))) {
    say(g, "%s", msg);
    free(sg);
    return;
  }
  if (!rebuild_world(g, preset, seed)) {
    say(g, "LOAD FAILED: COULD NOT CREATE WORLD");
    free(sg);
    return;
  }
  /* Fill the log before anything streams (see rebuild_world). */
  world_edits_suppress(&g->world, true);
  if (save_load(sg, msg, sizeof(msg))) {
    save_apply(g, sg);
  } else {
    say(g, "%s", msg);
  }
  world_edits_suppress(&g->world, false);
  free(sg);
  game_enter_world(g);
}

static void do_save(Game *g) {
  char msg[96];
  save_write(g, msg, sizeof(msg));
  say(g, "%s", msg);
}

/* --------------------------------------------------------------- streaming */

/* Walks chunks in rings around the player so the closest work happens first.
 * Returns true when something inside max_r is still missing. */
static bool stream_update(Game *g, int gen_budget, int mesh_budget, int max_r) {
  World *w = &g->world;
  int pcx = (int)(g->player.pos.x / CHUNK_XZ);
  int pcz = (int)(g->player.pos.z / CHUNK_XZ);
  int r_out = fox_maxi(g->world.gx, g->world.gz) + 2;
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

  /* let go of GPU memory for chunks the player has left behind */
  for (int cz = pcz - r_out; cz <= pcz + r_out; ++cz) {
    for (int cx = pcx - r_out; cx <= pcx + r_out; ++cx) {
      if (!chunk_inb(w, cx, cz)) continue;
      int d = fox_maxi(abs(cx - pcx), abs(cz - pcz));
      if (d > max_r + 2) {
        Chunk *c = world_chunk(w, cx, cz);
        if (c && c->has_mesh) {
          c->has_mesh = false;
          int idx = chunk_index(w, cx, cz);
          if (idx >= 0 && idx < g->rend.chunk_count && g->rend.chunks[idx].valid) {
            GLuint v[4] = {g->rend.chunks[idx].vbo_s, g->rend.chunks[idx].ibo_s,
                           g->rend.chunks[idx].vbo_w, g->rend.chunks[idx].ibo_w};
            glDeleteBuffers(4, v);
            memset(&g->rend.chunks[idx], 0, sizeof(ChunkGpu));
          }
        }
      }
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

static void interact(Game *g, const Intent *in) {
  World *w = &g->world;
  Player *p = &g->player;

  if (in->press[ACT_NEXT]) p->sel = (p->sel + 1) % HOTBAR_SLOTS;
  if (in->press[ACT_PREV]) p->sel = (p->sel + HOTBAR_SLOTS - 1) % HOTBAR_SLOTS;
  if (in->hotbar_pick >= 0 && in->hotbar_pick < HOTBAR_SLOTS) p->sel = in->hotbar_pick;

  if (in->act[ACT_BREAK] && p->act_cooldown <= 0.0f) {
    if (p->has_target && p->target != BLK_WATER) {
      Block b = p->target;
      world_set(w, p->tx, p->ty, p->tz, BLK_AIR);
      player_hotbar_give(p, b);
      p->act_cooldown = 0.22f;
      player_update_target(p, w);
    }
  } else if (in->act[ACT_PLACE] && p->act_cooldown <= 0.0f) {
    int bx = p->tx + p->nx, by = p->ty + p->ny, bz = p->tz + p->nz;
    Block put = (Block)p->hotbar[p->sel];
    if (put != BLK_AIR && world_inb(w, bx, by, bz)) {
      Block cur = world_get(w, bx, by, bz);
      bool solid = k_blocks[put].solid;
      if ((cur == BLK_AIR || cur == BLK_WATER) && !(solid && place_intersects_player(p, bx, by, bz))) {
        world_set(w, bx, by, bz, put);
        p->act_cooldown = 0.22f;
        player_update_target(p, w);
      }
    }
  }
}

/* -------------------------------------------------------------- lifecycle */

bool game_init(Game *g, WorldPreset preset, uint32_t seed) {
  memset(g, 0, sizeof(*g));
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
  build_title_menu(g);
  g->state = FOX_TITLE;
}

bool game_enter_world(Game *g) {
  g->state = FOX_LOAD;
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
  hud_free(&g->hud);
  if (g->tex_font) glDeleteTextures(1, &g->tex_font);
  if (g->tex_atlas) glDeleteTextures(1, &g->tex_atlas);
  renderer_free(&g->rend);
  world_free(&g->world);
}

/* The NEW WORLD screen: preset on one row, seed on the next. Left/right adjust
 * the highlighted row; the seed is a number you step by one, or type nothing -
 * random when it starts at 0 and the player did not pass --seed. */
static void newworld_adjust(Game *g, int dir_x, bool vertical) {
  if (vertical) {
    menu_move(&g->menu, dir_x);
    return;
  }
  if (g->menu.sel == 0) {
    int p = (int)g->nw.preset + dir_x;
    if (p < 0) p = WP_COUNT - 1;
    if (p >= WP_COUNT) p = 0;
    g->nw.preset = (WorldPreset)p;
  } else {
    long s = (long)g->nw.seed + dir_x * (g->nw.seed > 9999 ? 100 : 1);
    if (s < 0) s = 0;
    g->nw.seed = (uint32_t)s;
    g->nw.seed_locked = false;
  }
}

static void title_activate(Game *g) {
  if (g->menu.sel == 0) {
    g->state = FOX_NEWWORLD;
    return;
  }
  continue_game(g);
}

static void pause_activate(Game *g) {
  switch (g->menu.sel) {
    case 0: g->state = FOX_PLAY; break;
    case 1: do_save(g); break;
    case 2: g->help_open = true; break;
    default: g->want_quit = true; break;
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
    case FOX_TITLE:
      if (in->nav_up) menu_move(&g->menu, -1);
      if (in->nav_down) menu_move(&g->menu, +1);
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) title_activate(g);
      if (in->press[ACT_QUIT]) g->want_quit = true;
      return true;

    case FOX_NEWWORLD:
      if (in->nav_up) newworld_adjust(g, -1, true);
      if (in->nav_down) newworld_adjust(g, +1, true);
      if (in->nav_left) newworld_adjust(g, -1, false);
      if (in->nav_right) newworld_adjust(g, +1, false);
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) start_new_world(g);
      if (in->press[ACT_SNEAK] || in->press[ACT_MENU]) g->state = FOX_TITLE; /* B / Esc back */
      return true;

    case FOX_PAUSE:
      if (in->nav_up) menu_move(&g->menu, -1);
      if (in->nav_down) menu_move(&g->menu, +1);
      if (in->press[ACT_JUMP] || in->press[ACT_PLACE]) pause_activate(g);
      if (in->press[ACT_HELP]) g->help_open = true;
      if (in->press[ACT_SNEAK]) g->state = FOX_PLAY; /* B resumes like a back button */
      return true;

    default:
      return false;
  }
}

void game_frame(Game *g, const Intent *in, float dt) {
  g->elapsed += dt;

  if (menu_frame(g, in)) return;

  if (in->press[ACT_MENU]) {
    build_pause_menu(g);
    g->state = FOX_PAUSE;
    return;
  }
  if (in->press[ACT_QUIT]) g->want_quit = true;
  if (in->press[ACT_HELP]) {
    g->help_open = true;
    return;
  }

  player_update(&g->player, &g->world, in, dt);
  interact(g, in);
  herd_update(&g->herd, &g->world, &g->player, dt);

  if (cfg.day_night) {
    g->time_of_day += dt / fox_maxf(30.0f, cfg.day_length_sec);
    if (g->time_of_day >= 1.0f) g->time_of_day -= 1.0f;
  }
  sky_update(&g->sky, g->time_of_day, cfg.day_night);

  int vr = fox_maxi(3, cfg.view_dist ? cfg.view_dist / CHUNK_XZ : g->world.spec->view_dist / CHUNK_XZ);
  stream_update(g, 1, 2, vr);

  if (g->status_time > 0.0f) g->status_time -= dt;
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
  hud_text_centered(h, FOX_NAME, y, 5, 0.98f, 0.62f, 0.20f, 1.0f);
  hud_text_centered(h, "a small world for a small fox", y + 44, 1, 0.75f, 0.78f, 0.82f, 1.0f);

  draw_menu(g, hh / 2 + 16);

  char buf[96];
  WorldPreset sp;
  uint32_t sd = 0;
  if (save_peek(&sp, &sd, NULL, 0))
    snprintf(buf, sizeof(buf), "SAVE: %s SEED %u", world_spec(sp)->name, sd);
  else
    snprintf(buf, sizeof(buf), "NO SAVE IN %s", cfg_data_dir());
  hud_text_centered(h, buf, hh - 64, 1, 0.7f, 0.72f, 0.75f, 1.0f);
  hud_text_centered(h, "UP DOWN SELECT   START QUIT", hh - 48, 1, 0.62f, 0.66f, 0.7f, 1.0f);
}

static void draw_newworld(Game *g) {
  Hud *h = &g->hud;
  int w = g->screen_w, hh = g->screen_h;
  hud_rect(h, 0, 0, w, hh, 0.05f, 0.07f, 0.10f, 1.0f);

  hud_text_centered(h, "NEW WORLD", hh / 8, 3, 0.98f, 0.62f, 0.20f, 1.0f);

  char buf[96];
  snprintf(buf, sizeof(buf), "SIZE    %s", world_spec(g->nw.preset)->name);
  int row_y = hh / 2 - 8;
  if (g->menu.sel == 0) hud_rect(h, w / 2 - 90, row_y - 3, 180, 17, 0.85f, 0.55f, 0.16f, 0.9f);
  hud_text_centered(h, buf, row_y, 2, 1.0f, 1.0f, 1.0f, 1.0f);

  if (g->nw.seed_locked)
    snprintf(buf, sizeof(buf), "SEED    %u", g->nw.seed);
  else
    snprintf(buf, sizeof(buf), "SEED    %u", g->nw.seed ? g->nw.seed : 0u);
  int seed_y = row_y + 24;
  if (g->menu.sel == 1) hud_rect(h, w / 2 - 90, seed_y - 3, 180, 17, 0.85f, 0.55f, 0.16f, 0.9f);
  hud_text_centered(h, buf, seed_y, 2, 1.0f, 1.0f, 1.0f, 1.0f);

  const char *hint = g->menu.sel == 1 && !g->nw.seed_locked
                         ? "LEFT RIGHT CHANGE   A START   B BACK"
                         : "UP DOWN   A START   B BACK";
  hud_text_centered(h, hint, hh - 48, 1, 0.62f, 0.66f, 0.7f, 1.0f);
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
                                "SHIFT  SNEAK / DOWN", "E      BREAK", "Q      PLACE"};
  static const char *kRight[] = {"F      FLY", "C      VIEW", "Z V    BLOCKS",
                                 "ESC    MENU", "H      HELP", "TAB    MOUSE"};
  int ly = top + 24;
  for (unsigned i = 0; i < sizeof(kLeft) / sizeof(kLeft[0]); ++i) {
    hud_text(h, kLeft[i], 24, ly + (int)i * 12, 1, 0.9f, 0.92f, 0.95f, 1.0f);
    hud_text(h, kRight[i], 24 + col_w, ly + (int)i * 12, 1, 0.9f, 0.92f, 0.95f, 1.0f);
  }

  int py = ly + 6 * 12 + 14;
  hud_text_centered(h, "PAD: STICK MOVE   RSTICK LOOK", py, 1, 0.8f, 0.85f, 0.88f, 1.0f);
  hud_text_centered(h, "A JUMP  B BACK  X BREAK  Y PLACE", py + 12, 1, 0.8f, 0.85f, 0.88f, 1.0f);
  hud_text_centered(h, "L/R SHOULDER BREAK/PLACE  SELECT FLY", py + 24, 1, 0.8f, 0.85f, 0.88f, 1.0f);
  hud_text_centered(h, "DPAD BLOCKS  L3 HELP  START MENU", py + 36, 1, 0.8f, 0.85f, 0.88f, 1.0f);

  hud_text_centered(h, "H OR B CLOSES", hh - 78, 1, 0.62f, 0.66f, 0.7f, 1.0f);
}

static void draw_pause(Game *g) {
  Hud *h = &g->hud;
  hud_rect(h, 0, 0, g->screen_w, g->screen_h, 0.0f, 0.0f, 0.0f, 0.6f);
  hud_text_centered(h, "PAUSED", g->screen_h / 4, 3, 0.98f, 0.62f, 0.20f, 1.0f);
  draw_menu(g, g->screen_h / 2 + 6);
  hud_text_centered(h, "UP DOWN SELECT   A CONFIRM   B RESUME", g->screen_h - 44, 1, 0.62f, 0.66f,
                    0.7f, 1.0f);
}

static void draw_hud(Game *g) {
  Hud *h = &g->hud;
  if (g->state == FOX_TITLE || g->state == FOX_NEWWORLD || g->state == FOX_LOAD) {
    hud_begin(h, &g->rend, g->screen_w, g->screen_h);
    if (g->state == FOX_TITLE) draw_title(g);
    else if (g->state == FOX_NEWWORLD) draw_newworld(g);
    else hud_text_centered(h, "LOADING...", g->screen_h / 2, 2, 0.9f, 0.9f, 0.9f, 1.0f);
    if (g->help_open) draw_help(g);
    hud_end(h);
    return;
  }
  hud_begin(h, &g->rend, g->screen_w, g->screen_h);

  /* crosshair */
  int cx = g->screen_w / 2, cy = g->screen_h / 2;
  hud_rect(h, cx - 5, cy, 11, 1, 1.0f, 1.0f, 1.0f, 0.75f);
  hud_rect(h, cx, cy - 5, 1, 11, 1.0f, 1.0f, 1.0f, 0.75f);

  char buf[128];
  snprintf(buf, sizeof(buf), "%d FPS  %d DRAW", g->fps, g->draws_last_frame);
  hud_text_shadow(h, buf, 6, 6, 1, 0.95f, 0.95f, 0.95f, 0.9f);

  snprintf(buf, sizeof(buf), "X %d  Y %d  Z %d", (int)g->player.pos.x, (int)g->player.pos.y,
           (int)g->player.pos.z);
  hud_text_shadow(h, buf, 6, 16, 1, 0.85f, 0.9f, 0.85f, 0.85f);

  int hours = (int)(g->time_of_day * 24.0f);
  int mins = (int)(fmodf(g->time_of_day * 24.0f, 1.0f) * 60.0f);
  snprintf(buf, sizeof(buf), "%02d:%02d  %s%s", hours, mins,
           g->player.flying ? "FLY" : "WALK", g->player.third_person ? "  3RD" : "  1ST");
  hud_text_shadow(h, buf, 6, 26, 1, 0.85f, 0.9f, 0.85f, 0.85f);

  snprintf(buf, sizeof(buf), "%d ANIMALS", herd_live(&g->herd));
  hud_text_shadow(h, buf, 6, 36, 1, 0.85f, 0.9f, 0.85f, 0.85f);

  /* hotbar */
  int slot = 26, gap = 3;
  int total = HOTBAR_SLOTS * slot + (HOTBAR_SLOTS - 1) * gap;
  int x0 = (g->screen_w - total) / 2;
  int y0 = g->screen_h - slot - 10;
  hud_rect(h, x0 - 4, y0 - 4, total + 8, slot + 8, 0.0f, 0.0f, 0.0f, 0.42f);
  for (int i = 0; i < HOTBAR_SLOTS; ++i) {
    int x = x0 + i * (slot + gap);
    Block b = (Block)g->player.hotbar[i];
    hud_rect(h, x, y0, slot, slot, 0.18f, 0.17f, 0.20f, 0.92f);
    if (b != BLK_AIR) hud_tile(h, k_blocks[b].tile[FACE_YP], x + 3, y0 + 3, slot - 6, slot - 6, 1.0f);
    if (i == g->player.sel) hud_frame_rect(h, x - 2, y0 - 2, slot + 4, slot + 4, 2, 1.0f, 0.85f, 0.45f, 1.0f);
  }
  if (g->player.hotbar[g->player.sel] != BLK_AIR) {
    hud_text_centered(h, k_blocks[(Block)g->player.hotbar[g->player.sel]].name, y0 - 14, 1, 1.0f,
                      0.92f, 0.7f, 0.95f);
  }

  if (g->status_time > 0.0f) {
    hud_text_centered(h, g->status, y0 - 30, 1, fox_clampf(0.4f + g->status_time, 0.0f, 1.0f),
                      fox_clampf(0.4f + g->status_time, 0.0f, 1.0f), fox_clampf(0.4f + g->status_time, 0.0f, 1.0f),
                      fox_clampf(g->status_time, 0.0f, 1.0f));
  }

  if (g->state == FOX_PAUSE) draw_pause(g);
  if (g->help_open) draw_help(g);
  hud_end(h);
}

void game_draw(Game *g) {
  if (g->state == FOX_TITLE || g->state == FOX_NEWWORLD) {
    /* No terrain yet: the menu is drawn over a flat clear, one draw call. */
    glClearColor(0.05f, 0.07f, 0.10f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    g->draws_last_frame = 0;
    draw_hud(g);
    return;
  }

  Camera cam;
  camera_from_player(&cam, g->player.pos, g->player.yaw, g->player.pitch, g->player.third_person,
                     cfg.third_dist, cfg.third_height, &g->world,
                     (float)g->screen_w / fox_maxf(1.0f, (float)g->screen_h));

  const vec3 *fc = &g->sky.fog_color;
  glClearColor(fc->x, fc->y, fc->z, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  mat4 proj, view, vp;
  m4_perspective(&proj, cam.fov_deg * 0.0174532924f, cam.aspect, cam.near_p, cam.far_p);
  m4_view(&view, cam.eye, cam.yaw, cam.pitch);
  m4_mul(&vp, &proj, &view);

  g->draws_last_frame = renderer_draw_world(&g->rend, &g->world, &cam, &g->sky);

  /* creatures: the fox herself plus whatever is wandering nearby. They are
   * simulated on a fixed step, so render them between the last two states. */
  renderer_boxes_reset(&g->rend);
  BoxInst tmp[RIG_MAX_BOXES];
  if (g->player.third_person) {
    int nb = rig_animal(tmp, RIG_MAX_BOXES, SPECIES_FOX, g->player.pos, g->player.yaw,
                        g->player.walk_phase, g->player.speed01, -g->player.pitch,
                        g->player.sneak ? 0.92f : 1.0f);
    for (int i = 0; i < nb; ++i) renderer_box(&g->rend, &tmp[i]);
  }
  herd_submit(&g->herd, &g->world, &g->rend, g->sim_alpha);

  int box_calls = renderer_draw_boxes(&g->rend, &vp, &cam.eye, &g->sky);
  if (fox_log_verbose())
    fox_log("boxes: %d animals, %d calls", herd_live(&g->herd), box_calls);
  g->draws_last_frame += box_calls;

  if (g->player.has_target && g->state == FOX_PLAY)
    renderer_draw_highlight(&g->rend, &vp, &cam.eye, &g->sky, g->player.tx, g->player.ty,
                            g->player.tz);

  draw_hud(g);
}
