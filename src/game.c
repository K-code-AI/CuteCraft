#include "game.h"
#include "animals.h"
#include "atlas.h"
#include "cfg.h"
#include "font.h"
#include "input.h"
#include "rigs.h"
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

void game_frame(Game *g, const Intent *in, float dt) {
  g->elapsed += dt;
  if (in->press[ACT_MENU]) g->state = (g->state == FOX_PAUSE) ? FOX_PLAY : FOX_PAUSE;
  if (in->press[ACT_QUIT]) g->want_quit = true;

  if (g->state == FOX_PAUSE) {
    player_update_target(&g->player, &g->world);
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

static void draw_hud(Game *g) {
  Hud *h = &g->hud;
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

  if (g->state == FOX_PAUSE) {
    hud_rect(h, 0, 0, g->screen_w, g->screen_h, 0.0f, 0.0f, 0.0f, 0.55f);
    hud_text_centered(h, FOX_NAME, 120, 4, 1.0f, 0.72f, 0.25f, 1.0f);
    hud_text_centered(h, "PAUSED", 160, 2, 0.95f, 0.95f, 0.95f, 1.0f);
    hud_text_centered(h, "START RESUME   SELECT SAVE   Y VIEW   X HELP", 210, 1, 0.8f, 0.85f, 0.85f,
                      1.0f);
  }
  hud_end(h);
}

void game_draw(Game *g) {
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
