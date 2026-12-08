/* CuteCraft - save and load. See save.h for the file format.
 *
 * The body is plain text on purpose: it sits next to cutecraft.cfg on a FAT
 * partition, and being able to read or fix it by hand matters more than a few
 * bytes. Writes go through fox_write_file_atomic, so an interrupted save can
 * never destroy the previous one. Allocation happens once per save, never per
 * frame.
 */
#include "save.h"
#include "cfg.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SAVE_MAGIC "cutecraft-save"
/* 2: the hotbar grew to twenty-one slots and the three colour swatches became
 * the full wheel. Version 1 files still load; see save_block_alias. */
#define SAVE_VERSION 2
#define SAVE_FIRST_VERSION 1
#define SAVE_NAME "cutecraft-save.txt"

/* Upper bound on edits we are willing to read back. 200k voxels is a very long
 * building session and roughly 4 MB of text - plenty for this game, and it
 * keeps a corrupt file from asking for an unreasonable allocation. */
#define SAVE_MAX_EDITS 200000

/* One slot per edit plus the fixed header lines, used to size the write buffer
 * in a single pass instead of growing it repeatedly. */
#define SAVE_LINE_ROOM 56

struct SaveGame {
  WorldPreset preset;
  uint32_t seed;
  char name[24];
  float time_of_day;
  float px, py, pz, yaw, pitch;
  bool flying;
  int hotbar[HOTBAR_SLOTS];
  int sel;
  int x[SAVE_MAX_EDITS];
  int y[SAVE_MAX_EDITS];
  int z[SAVE_MAX_EDITS];
  uint8_t b[SAVE_MAX_EDITS];
  int n_edits;
};

void save_path(char *out, int out_len) {
  snprintf(out, out_len, "%s/%s", cfg_data_dir(), SAVE_NAME);
}

size_t save_game_size(void) { return sizeof(SaveGame); }

/* ------------------------------------------------------------------ writing */

bool save_write(Game *g, char *msg, int msg_len) {
  char path[600];
  save_path(path, sizeof(path));

  int n_edits = world_delta_count(&g->world);
  size_t cap = (size_t)(n_edits + 32) * SAVE_LINE_ROOM;
  char *buf = (char *)malloc(cap);
  if (!buf) {
    snprintf(msg, msg_len, "SAVE FAILED: out of memory");
    return false;
  }

#define PUT(...)                                       \
  do {                                                 \
    int n_ = snprintf(buf + used, cap - used, __VA_ARGS__); \
    if (n_ < 0 || (size_t)n_ >= cap - used) {          \
      free(buf);                                       \
      snprintf(msg, msg_len, "SAVE FAILED: buffer");   \
      return false;                                    \
    }                                                  \
    used += (size_t)n_;                                \
  } while (0)

  size_t used = 0;
  PUT("%s %d\n", SAVE_MAGIC, SAVE_VERSION);
  PUT("world = %s\n", world_spec(g->world.preset)->name);
  PUT("seed = %u\n", g->world.seed);
  PUT("name = %s\n", g->world_name);
  PUT("time = %.4f\n", (double)g->time_of_day);
  PUT("player = %.3f %.3f %.3f %.4f %.4f %d\n", (double)g->player.pos.x,
      (double)g->player.pos.y, (double)g->player.pos.z, (double)g->player.yaw,
      (double)g->player.pitch, g->player.flying ? 1 : 0);
  PUT("hotbar =");
  for (int i = 0; i < HOTBAR_SLOTS; ++i) PUT(" %s", k_blocks[(Block)g->player.hotbar[i]].name);
  PUT("\n");
  PUT("select = %d\n", g->player.sel);

  /* Walk the saved log in slot order. The order does not matter: each line is
   * an absolute voxel, applied once the chunk's base terrain exists. */
  int wrote = 0;
  int cursor;
  world_deltas_iter_start(&g->world, &cursor);
  int ex, ey, ez;
  Block eb;
  while (world_deltas_next(&g->world, &cursor, &ex, &ey, &ez, &eb)) {
    PUT("edit = %d %d %d %s\n", ex, ey, ez, k_blocks[eb].name);
    wrote++;
  }
#undef PUT

  if (!fox_write_file_atomic(path, buf, used)) {
    free(buf);
    snprintf(msg, msg_len, "SAVE FAILED: %s", path);
    fox_log("save: cannot write %s", path);
    return false;
  }
  free(buf);
  fox_log("saved %d edits to %s", wrote, path);
  snprintf(msg, msg_len, "Saved %d edits", wrote);
  return true;
}

/* -------------------------------------------------------------------- reading */

static Block block_by_name(const char *s) {
  for (int i = 0; i < BLK_COUNT; ++i)
    if (strcasecmp(s, k_blocks[i].name) == 0) return (Block)i;
  return BLK_AIR;
}

/* Trims leading blanks and the trailing newline in place. */
static char *trim_line(char *s) {
  while (*s == ' ' || *s == '\t') s++;
  size_t n = strlen(s);
  while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = '\0';
  return s;
}

/* Names that older saves used before the colour wheel replaced them. */
static const char *save_block_alias(const char *name) {
  if (!strcmp(name, "TEAL")) return "BLUE-GREEN";
  return name;
}

/* Parses the file into `out`. When out is NULL only the header is kept, which
 * is all the title screen needs to offer CONTINUE with the right preset. */
static bool save_parse(const char *text, SaveGame *out, WorldPreset *p_preset, uint32_t *p_seed,
                       char *p_name, int name_len, int *p_edits, char *msg, int msg_len) {
  WorldPreset preset = cfg.preset;
  uint32_t seed = cfg.seed;
  char name[24] = "";
  double t = 0.28;
  double px = 0, py = -1, pz = 0, yaw = 0.6, pitch = -0.12;
  int flying = 0;
  int hot[HOTBAR_SLOTS] = {0};
  int sel = 0;
  int nedit = 0;
  bool have_edits = out != NULL;

  if (out) out->n_edits = 0;

  char *work = strdup(text);
  if (!work) {
    snprintf(msg, msg_len, "LOAD FAILED: out of memory");
    return false;
  }

  char *line = work;
  bool first = true;
  while (line) {
    char *nl = strchr(line, '\n');
    if (nl) *nl++ = '\0';
    char *s = trim_line(line);
    line = nl;

    if (first) {
      first = false;
      int ver = 0;
      char magic[32];
      if (sscanf(s, "%31s %d", magic, &ver) != 2 || strcmp(magic, SAVE_MAGIC) != 0) {
        snprintf(msg, msg_len, "LOAD FAILED: not a CuteCraft save");
        free(work);
        return false;
      }
      if (ver < SAVE_FIRST_VERSION || ver > SAVE_VERSION) {
        snprintf(msg, msg_len, "LOAD FAILED: save version %d", ver);
        free(work);
        return false;
      }
      continue;
    }

    char *eq = strchr(s, '=');
    if (!eq) continue; /* tolerate a comment or a stray line */
    *eq = '\0';
    char *key = trim_line(s);
    char *val = trim_line(eq + 1);

    if (!strcmp(key, "world")) {
      preset = world_preset_by_name(val, preset);
    } else if (!strcmp(key, "seed")) {
      seed = (uint32_t)strtoul(val, NULL, 10);
    } else if (!strcmp(key, "name")) {
      snprintf(name, sizeof(name), "%s", val);
    } else if (!strcmp(key, "time")) {
      t = strtod(val, NULL);
    } else if (!strcmp(key, "player")) {
      if (sscanf(val, "%lf %lf %lf %lf %lf %d", &px, &py, &pz, &yaw, &pitch, &flying) < 5) {
        snprintf(msg, msg_len, "LOAD FAILED: bad player line");
        free(work);
        return false;
      }
    } else if (!strcmp(key, "hotbar")) {
      char *tok = strtok(val, " ");
      int i = 0;
      while (tok && i < HOTBAR_SLOTS) {
        hot[i++] = (int)block_by_name(save_block_alias(tok));
        tok = strtok(NULL, " ");
      }
    } else if (!strcmp(key, "select")) {
      sel = atoi(val);
    } else if (!strcmp(key, "edit")) {
      int ex, ey, ez;
      char bname[24];
      if (sscanf(val, "%d %d %d %23s", &ex, &ey, &ez, bname) == 4) {
        if (nedit >= SAVE_MAX_EDITS) {
          snprintf(msg, msg_len, "LOAD FAILED: too many edits");
          free(work);
          return false;
        }
        if (have_edits) {
          out->x[nedit] = ex;
          out->y[nedit] = ey;
          out->z[nedit] = ez;
          out->b[nedit] = (uint8_t)block_by_name(bname);
        }
        nedit++;
      }
    }
  }
  free(work);

  if (p_preset) *p_preset = preset;
  if (p_seed) *p_seed = seed;
  if (p_name && name_len > 0) snprintf(p_name, (size_t)name_len, "%s", name);
  if (p_edits) *p_edits = nedit;
  if (!out) return true;

  out->preset = preset;
  out->seed = seed;
  snprintf(out->name, sizeof(out->name), "%s", name);
  out->time_of_day = (float)t;
  out->px = (float)px;
  out->py = (float)py;
  out->pz = (float)pz;
  out->yaw = (float)yaw;
  out->pitch = (float)pitch;
  out->flying = flying != 0;
  /* A save written before a slot existed, or naming a block that has since
   * been renamed away, falls back to the starter palette for that slot. */
  for (int i = 0; i < HOTBAR_SLOTS; ++i)
    out->hotbar[i] = (hot[i] != (int)BLK_AIR) ? hot[i] : k_hotbar_default[i];
  out->sel = fox_clampi(sel, 0, HOTBAR_SLOTS - 1);
  out->n_edits = nedit;
  return true;
}

bool save_exists(void) {
  WorldPreset p;
  return save_peek(&p, NULL, NULL, 0, NULL, 0);
}

bool save_peek(WorldPreset *preset_out, uint32_t *seed_out, char *name_out, int name_len,
               char *msg, int msg_len) {
  char path[600];
  save_path(path, sizeof(path));
  size_t len = 0;
  void *raw = fox_read_file(path, &len);
  if (!raw) {
    if (msg && msg_len) snprintf(msg, msg_len, "No save in %s", cfg_data_dir());
    return false;
  }
  bool ok = save_parse((const char *)raw, NULL, preset_out, seed_out, name_out, name_len, NULL,
                       msg, msg_len);
  free(raw);
  if (!ok) return false;
  if (msg && msg_len) msg[0] = '\0';
  return true;
}

bool save_load(SaveGame *out, char *msg, int msg_len) {
  char path[600];
  save_path(path, sizeof(path));
  size_t len = 0;
  void *raw = fox_read_file(path, &len);
  if (!raw) {
    snprintf(msg, msg_len, "LOAD FAILED: no %s", path);
    return false;
  }
  bool ok = save_parse((const char *)raw, out, NULL, NULL, NULL, 0, NULL, msg, msg_len);
  free(raw);
  if (!ok) return false;
  fox_log("loaded %s: world %s seed %u, %d edits", path, world_spec(out->preset)->name, out->seed,
          out->n_edits);
  return true;
}

/* ------------------------------------------------------------------- applying */

void save_apply(Game *g, const SaveGame *s) {
  /* Edits are put by hand; the caller keeps world_set's own bookkeeping off
   * until streaming starts (see save.h). */
  world_deltas_reset(&g->world);
  for (int i = 0; i < s->n_edits; ++i) {
    if (!world_inb(&g->world, s->x[i], s->y[i], s->z[i])) continue;
    world_deltas_put(&g->world, s->x[i], s->y[i], s->z[i], (Block)s->b[i]);
  }

  g->time_of_day = fox_clampf(s->time_of_day, 0.0f, 1.0f);
  sky_update(&g->sky, g->time_of_day, cfg.day_night);
  snprintf(g->world_name, sizeof(g->world_name), "%s", s->name);

  if (world_inb(&g->world, (int)s->px, (int)s->py, (int)s->pz)) {
    g->player.pos = v3(s->px, s->py, s->pz);
    g->player.vel = v3(0.0f, 0.0f, 0.0f);
  } else {
    float sp[3];
    world_find_spawn(&g->world, sp);
    g->player.pos = v3(sp[0], sp[1], sp[2]);
    g->player.vel = v3(0.0f, 0.0f, 0.0f);
  }
  g->player.yaw = s->yaw;
  /* The model carries its own heading, which normally trails the camera. On a load
   * there is no trailing to do: it starts out looking the way the eye does, instead
   * of at whatever direction the game booted into until the player takes a step. */
  g->player.body_yaw = s->yaw;
  g->player.pitch = fox_clampf(s->pitch, -1.55f, 1.55f);
  g->player.flying = s->flying;
  for (int i = 0; i < HOTBAR_SLOTS; ++i) {
    Block b = (Block)s->hotbar[i];
    g->player.hotbar[i] = (b >= 0 && b < BLK_COUNT) ? (int)b : (int)BLK_AIR;
  }
  g->player.sel = s->sel;

  /* Every chunk has to be meshed again: one far from the player may already sit
   * on the GPU built from raw terrain, without its saved edit. */
  for (int cz = 0; cz < g->world.gz; ++cz)
    for (int cx = 0; cx < g->world.gx; ++cx) {
      renderer_free_chunk(&g->rend, cx, cz);
      Chunk *c = world_chunk(&g->world, cx, cz);
      if (c && c->gen) c->dirty = 1;
    }
  player_update_target(&g->player, &g->world);
}

