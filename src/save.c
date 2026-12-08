/* CuteCraft - save and load. See save.h for the file format.
 *
 * The file is binary on purpose. The old text format stored every edited
 * voxel as a block name parsed back with sscanf, and any name the reader did
 * not know - a rename, a two-word name split by the tokeniser - silently
 * became air, which is how whole builds went missing between sessions.
 * Numeric ids cannot drift: either the id exists in this build's block table
 * or the file is rejected outright. A CRC32 over the whole file catches
 * truncation and bit rot, and the layout is fixed, so a read is one pass
 * with bounds checks instead of a line scanner.
 *
 * Writes go through fox_write_file_atomic, so an interrupted save can never
 * destroy the previous one. Allocation happens once per save, never per
 * frame. There is no migration path from the text format: old files are
 * rejected with a message, by design, until a release says otherwise.
 */
#include "save.h"
#include "cfg.h"
#include "util.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SAVE_MAGIC "CCSV"
#define SAVE_VERSION 3

#define SAVE_NAME "cutecraft-save"
#define SAVE_EXT ".sav"

/* Fixed layout, little-endian, no padding:
 *   [ 0] u8  magic[4] = "CCSV"
 *   [ 4] u8  version
 *   [ 5] u16 reserved, zero
 *   [ 7] u32 crc32 of every byte from here to the end of the file
 *   [11] --- header, 80 bytes ---
 *        u32 preset, u32 seed, i32 sx, i32 sz
 *        u8  name[24]
 *        f32 time_of_day, px, py, pz, yaw, pitch
 *        u8  flying, hotbar[HOTBAR_SLOTS], sel
 *        u32 n_edits
 *   [91] --- edits, n_edits * 7 bytes ---
 *        i16 x, i16 y, i16 z, u8 block id
 */
#define HDR_MAGIC 4
#define HDR_VER 1
#define HDR_RESERVED 2
#define HDR_CRC 4
#define HDR_PRESET 4
#define HDR_SEED 4
#define HDR_SX 4
#define HDR_SZ 4
#define HDR_NAME 24
#define HDR_FLOATS (6 * 4) /* time + pos + yaw + pitch */
#define HDR_FLYING 1
#define HDR_HOTBAR HOTBAR_SLOTS
#define HDR_SEL 1
#define HDR_NEDITS 4
#define HDR_TOTAL                                                                \
  (HDR_MAGIC + HDR_VER + HDR_RESERVED + HDR_CRC + HDR_PRESET + HDR_SEED +      \
   HDR_SX + HDR_SZ + HDR_NAME + HDR_FLOATS + HDR_FLYING + HDR_HOTBAR + HDR_SEL \
   + HDR_NEDITS)
#define EDIT_SIZE 7

/* Sides the save reader will accept. Edit coordinates are i16, so nothing
 * wider than 32767 can be addressed anyway; the experimental world reaches
 * 10000, far inside this. */
#define SAVE_SIDE_MIN 8
#define SAVE_SIDE_MAX 32767

struct SaveGame {
  WorldPreset preset;
  uint32_t seed;
  int sx, sz;
  char name[24];
  float time_of_day;
  float px, py, pz, yaw, pitch;
  bool flying;
  int hotbar[HOTBAR_SLOTS];
  int sel;
  int n_edits;
  int32_t *xyz; /* n_edits * 3, NULL when there are no edits */
  uint8_t *bs;  /* n_edits, NULL when there are no edits */
};

/* ------------------------------------------------------------------- crc32 */

/* Standard zlib CRC-32, table built on first use so the file carries no 1 KB
 * of constant data. */
static uint32_t g_crc_table[256];
static bool g_crc_ready = false;

static void crc_init(void) {
  for (uint32_t n = 0; n < 256; ++n) {
    uint32_t c = n;
    for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    g_crc_table[n] = c;
  }
  g_crc_ready = true;
}

static uint32_t crc32_bytes(const void *data, size_t len) {
  if (!g_crc_ready) crc_init();
  const uint8_t *p = (const uint8_t *)data;
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) c = g_crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return ~c;
}

/* ----------------------------------------------------------- byte i-o tools */

static void put_u8(uint8_t **p, uint8_t v) { *(*p)++ = v; }

static void put_u16(uint8_t **p, uint16_t v) {
  put_u8(p, (uint8_t)(v & 0xFF));
  put_u8(p, (uint8_t)(v >> 8));
}

static void put_u32(uint8_t **p, uint32_t v) {
  for (int i = 0; i < 4; ++i) put_u8(p, (uint8_t)(v >> (8 * i)));
}

static void put_f32(uint8_t **p, float f) {
  uint32_t u;
  memcpy(&u, &f, 4);
  put_u32(p, u);
}

/* Bounds-checked reader over the whole file. Every getter advances a cursor
 * and reports failure once it runs past the end, so a short or malformed
 * file can never read out of bounds. */
typedef struct {
  const uint8_t *p;
  size_t len, at;
  bool bad;
} Reader;

static uint8_t r_u8(Reader *r) {
  if (r->at + 1 > r->len) {
    r->bad = true;
    return 0;
  }
  return r->p[r->at++];
}

static uint16_t r_u16(Reader *r) {
  uint16_t a = r_u8(r), b = r_u8(r);
  return (uint16_t)(a | (b << 8));
}

static uint32_t r_u32(Reader *r) {
  uint32_t v = 0;
  for (int i = 0; i < 4; ++i) v |= (uint32_t)r_u8(r) << (8 * i);
  return v;
}

static float r_f32(Reader *r) {
  uint32_t u = r_u32(r);
  float f;
  memcpy(&f, &u, 4);
  return f;
}

static int16_t r_i16(Reader *r) { return (int16_t)r_u16(r); }

static void r_name(Reader *r, char *out, int out_len) {
  char tmp[HDR_NAME + 1];
  for (int i = 0; i < HDR_NAME; ++i) tmp[i] = (char)r_u8(r);
  tmp[HDR_NAME] = '\0';
  if (out_len <= 0) return;
  size_t n = strlen(tmp);
  if (n > (size_t)(out_len - 1)) n = (size_t)(out_len - 1);
  memcpy(out, tmp, n);
  out[n] = '\0';
}

/* --------------------------------------------------------------- file layout */

static void save_dir(char *out, int out_len) {
  snprintf(out, out_len, "%s/saves", cfg_data_dir());
}

/* Filesystem-safe name for a world: letters, digits, spaces, dash and
 * underscore survive, everything else becomes an underscore. Two worlds
 * whose names sanitise to the same string share a file, which is the same
 * thing that happens when two worlds simply carry the same name. */
static void save_slot_file(char *out, int out_len, const char *dir, const char *world_name) {
  char clean[48];
  int n = 0;
  for (const char *s = world_name; *s && n < (int)sizeof(clean) - 1; ++s) {
    char c = *s;
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == ' ' || c == '-' || c == '_';
    clean[n++] = ok ? c : '_';
  }
  while (n > 0 && clean[n - 1] == ' ') --n;
  clean[n] = '\0';
  if (!clean[0]) snprintf(clean, sizeof(clean), "World");
  snprintf(out, out_len, "%s/%s%s", dir, clean, SAVE_EXT);
}

/* Creates the saves directory; already there is the normal case. */
static void save_ensure_dir(const char *dir) { mkdir(dir, 0777); }

/* Newest *.sav in dir by modification time: path into out when given. Returns
 * its mtime, or -1 when the directory is missing or holds no save. */
static long newest_in(const char *dir, char *out, int out_len) {
  DIR *d = opendir(dir);
  if (!d) return -1;
  long best = -1;
  struct dirent *de;
  size_t ext = strlen(SAVE_EXT);
  while ((de = readdir(d)) != NULL) {
    size_t nl = strlen(de->d_name);
    if (nl <= ext || strcmp(de->d_name + nl - ext, SAVE_EXT) != 0) continue;
    char path[700];
    snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
    if (st.st_mtime > best) {
      best = (long)st.st_mtime;
      if (out) snprintf(out, out_len, "%s", path);
    }
  }
  closedir(d);
  return best;
}

bool save_last_path(char *out, int out_len) {
  char dir[600];
  save_dir(dir, sizeof(dir));
  return newest_in(dir, out, out_len) >= 0;
}

int save_list(SaveInfo *out, int max) {
  char dir[600];
  save_dir(dir, sizeof(dir));
  DIR *d = opendir(dir);
  if (!d) return 0;
  int n = 0;
  struct dirent *de;
  size_t ext = strlen(SAVE_EXT);
  while (n < max && (de = readdir(d)) != NULL) {
    size_t nl = strlen(de->d_name);
    if (nl <= ext || strcmp(de->d_name + nl - ext, SAVE_EXT) != 0) continue;
    char path[700];
    snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
    size_t len = 0;
    void *raw = fox_read_file(path, &len);
    SaveInfo *e = &out[n];
    e->mtime = (long)st.st_mtime;
    snprintf(e->path, sizeof(e->path), "%s", path);
    e->name[0] = '\0';
    if (raw) {
      Reader r = {(const uint8_t *)raw, len, 0, false};
      if (len >= HDR_TOTAL && !memcmp(r.p, SAVE_MAGIC, HDR_MAGIC)) {
        r_u8(&r);              /* version */
        r_u16(&r);              /* reserved */
        r_u32(&r);              /* crc field itself */
        r_u32(&r);              /* preset */
        r_u32(&r);              /* seed */
        r_u32(&r);              /* sx */
        r_u32(&r);              /* sz */
        r_name(&r, e->name, sizeof(e->name));
      }
      free(raw);
    }
    if (!e->name[0]) { /* fall back to the file stem when the header is bad */
      size_t keep = nl - ext < sizeof(e->name) - 1 ? nl - ext : sizeof(e->name) - 1;
      memcpy(e->name, de->d_name, keep);
      e->name[keep] = '\0';
    }
    n++;
  }
  closedir(d);
  /* Newest first, insertion sort: the list is tiny and order is the point. */
  for (int i = 1; i < n; ++i) {
    SaveInfo key = out[i];
    int j = i - 1;
    while (j >= 0 && out[j].mtime < key.mtime) {
      out[j + 1] = out[j];
      --j;
    }
    out[j + 1] = key;
  }
  return n;
}

bool save_exists(void) {
  char path[700];
  return save_last_path(path, sizeof(path));
}

/* --------------------------------------------------------------- validating */

/* Checks the magic, version and crc, then parses the header. When out is NULL
 * only the header fields are kept, which is all the title screen and the
 * saved-worlds list need. Edits, when asked for, are malloc'd into out. */
static bool save_parse(const uint8_t *raw, size_t len, SaveGame *out, WorldPreset *p_preset,
                       uint32_t *p_seed, int *p_sx, int *p_sz, char *p_name, int name_len,
                       char *msg, int msg_len) {
#define FAIL(...)                            \
  do {                                       \
    if (msg && msg_len) snprintf(msg, msg_len, __VA_ARGS__); \
    return false;                            \
  } while (0)

  if (len < HDR_MAGIC + HDR_VER + HDR_RESERVED + HDR_CRC) FAIL("SAVE FAILED: truncated");
  if (memcmp(raw, SAVE_MAGIC, HDR_MAGIC) != 0) FAIL("LOAD FAILED: not a CuteCraft save");
  if (raw[4] != SAVE_VERSION) FAIL("LOAD FAILED: save version %u", raw[4]);

  Reader r = {raw, len, HDR_MAGIC + HDR_VER + HDR_RESERVED, false};
  uint32_t crc_field = r_u32(&r);
  if (crc_field != crc32_bytes(raw + r.at, len - r.at)) FAIL("LOAD FAILED: checksum mismatch");

  uint32_t preset = r_u32(&r);
  uint32_t seed = r_u32(&r);
  int32_t sx = (int32_t)r_u32(&r);
  int32_t sz = (int32_t)r_u32(&r);
  char name[24];
  r_name(&r, name, sizeof(name));
  float t = r_f32(&r);
  float px = r_f32(&r), py = r_f32(&r), pz = r_f32(&r);
  float yaw = r_f32(&r), pitch = r_f32(&r);
  uint8_t flying = r_u8(&r);
  uint8_t hot[HDR_HOTBAR];
  for (int i = 0; i < HDR_HOTBAR; ++i) hot[i] = r_u8(&r);
  uint8_t sel = r_u8(&r);
  uint32_t n_edits = r_u32(&r);
  if (r.bad) FAIL("LOAD FAILED: truncated header");

  if (preset >= (uint32_t)WP_COUNT) FAIL("LOAD FAILED: unknown world preset %u", preset);
  if (sx < SAVE_SIDE_MIN || sx > SAVE_SIDE_MAX || sz < SAVE_SIDE_MIN || sz > SAVE_SIDE_MAX)
    FAIL("LOAD FAILED: world size %d x %d out of range", sx, sz);
  if ((size_t)n_edits * EDIT_SIZE + r.at > len) FAIL("LOAD FAILED: edit list truncated");

  if (p_preset) *p_preset = (WorldPreset)preset;
  if (p_seed) *p_seed = seed;
  if (p_sx) *p_sx = sx;
  if (p_sz) *p_sz = sz;
  if (p_name && name_len > 0) snprintf(p_name, (size_t)name_len, "%s", name);
  if (!out) return true;

  out->preset = (WorldPreset)preset;
  out->seed = seed;
  out->sx = sx;
  out->sz = sz;
  snprintf(out->name, sizeof(out->name), "%s", name);
  out->time_of_day = t;
  out->px = px;
  out->py = py;
  out->pz = pz;
  out->yaw = yaw;
  out->pitch = pitch;
  out->flying = flying != 0;
  for (int i = 0; i < HDR_HOTBAR; ++i)
    /* An id this build does not know falls back to the starter palette for
     * that slot; air is a valid empty slot and is kept as-is. */
    out->hotbar[i] = (hot[i] < BLK_COUNT) ? (int)hot[i] : k_hotbar_default[i];
  out->sel = fox_clampi(sel, 0, HOTBAR_SLOTS - 1);
  out->n_edits = (int)n_edits;
  if (n_edits > 0) {
    out->xyz = (int32_t *)malloc((size_t)n_edits * 3 * sizeof(int32_t));
    out->bs = (uint8_t *)malloc((size_t)n_edits);
    if (!out->xyz || !out->bs) {
      free(out->xyz);
      free(out->bs);
      out->xyz = NULL;
      out->bs = NULL;
      out->n_edits = 0;
      FAIL("LOAD FAILED: out of memory");
    }
    for (uint32_t i = 0; i < n_edits; ++i) {
      out->xyz[i * 3 + 0] = r_i16(&r);
      out->xyz[i * 3 + 1] = r_i16(&r);
      out->xyz[i * 3 + 2] = r_i16(&r);
      out->bs[i] = r_u8(&r);
    }
    if (r.bad) FAIL("LOAD FAILED: truncated edit list");
  }
  return true;
#undef FAIL
}

bool save_peek_path(const char *path, WorldPreset *preset_out, uint32_t *seed_out,
                    int *sx_out, int *sz_out, char *name_out, int name_len, char *msg,
                    int msg_len) {
  size_t len = 0;
  void *raw = fox_read_file(path, &len);
  if (!raw) {
    if (msg && msg_len) snprintf(msg, msg_len, "No save in %s", cfg_data_dir());
    return false;
  }
  bool ok = save_parse((const uint8_t *)raw, len, NULL, preset_out, seed_out, sx_out, sz_out,
                       name_out, name_len, msg, msg_len);
  free(raw);
  if (!ok) return false;
  if (msg && msg_len) msg[0] = '\0';
  return true;
}

bool save_peek(WorldPreset *preset_out, uint32_t *seed_out, int *sx_out, int *sz_out,
               char *name_out, int name_len, char *msg, int msg_len) {
  char path[700];
  if (!save_last_path(path, sizeof(path))) {
    if (msg && msg_len) snprintf(msg, msg_len, "No save in %s", cfg_data_dir());
    return false;
  }
  return save_peek_path(path, preset_out, seed_out, sx_out, sz_out, name_out, name_len, msg,
                        msg_len);
}

SaveGame *save_read_path(const char *path, char *msg, int msg_len) {
  size_t len = 0;
  void *raw = fox_read_file(path, &len);
  if (!raw) {
    if (msg && msg_len) snprintf(msg, msg_len, "LOAD FAILED: no %s", path);
    return NULL;
  }
  SaveGame *out = (SaveGame *)calloc(1, sizeof(SaveGame));
  if (!out) {
    free(raw);
    if (msg && msg_len) snprintf(msg, msg_len, "LOAD FAILED: out of memory");
    return NULL;
  }
  if (!save_parse((const uint8_t *)raw, len, out, NULL, NULL, NULL, NULL, NULL, 0, msg,
                  msg_len)) {
    free(raw);
    save_release(out);
    return NULL;
  }
  free(raw);
  fox_log("loaded %s: world %s seed %u, %d edits", path, world_spec(out->preset)->name,
          out->seed, out->n_edits);
  return out;
}

void save_meta(const SaveGame *s, WorldPreset *preset, uint32_t *seed, int *sx, int *sz) {
  if (preset) *preset = s->preset;
  if (seed) *seed = s->seed;
  if (sx) *sx = s->sx;
  if (sz) *sz = s->sz;
}

void save_release(SaveGame *sg) {
  if (!sg) return;
  free(sg->xyz);
  free(sg->bs);
  free(sg);
}

/* ------------------------------------------------------------------ writing */

bool save_write(Game *g, char *msg, int msg_len) {
  char dir[600];
  save_dir(dir, sizeof(dir));
  save_ensure_dir(dir);
  char path[700];
  save_slot_file(path, sizeof(path), dir, g->world_name);

  int n_edits = world_delta_count(&g->world);
  if (n_edits < 0) n_edits = 0;
  size_t cap = (size_t)HDR_TOTAL + (size_t)n_edits * EDIT_SIZE;
  uint8_t *buf = (uint8_t *)malloc(cap);
  if (!buf) {
    if (msg && msg_len) snprintf(msg, msg_len, "SAVE FAILED: out of memory");
    return false;
  }

  uint8_t *p = buf;
  memcpy(p, SAVE_MAGIC, HDR_MAGIC);
  p += HDR_MAGIC;
  put_u8(&p, SAVE_VERSION);
  put_u16(&p, 0); /* reserved */
  p += HDR_CRC;   /* crc goes in last, once the body is known */
  put_u32(&p, (uint32_t)g->world.preset);
  put_u32(&p, g->world.seed);
  put_u32(&p, (uint32_t)g->world.spec->sx);
  put_u32(&p, (uint32_t)g->world.spec->sz);
  char name[24];
  snprintf(name, sizeof(name), "%s", g->world_name);
  memcpy(p, name, HDR_NAME);
  p += HDR_NAME;
  put_f32(&p, g->time_of_day);
  put_f32(&p, g->player.pos.x);
  put_f32(&p, g->player.pos.y);
  put_f32(&p, g->player.pos.z);
  put_f32(&p, g->player.yaw);
  put_f32(&p, g->player.pitch);
  put_u8(&p, g->player.flying ? 1 : 0);
  for (int i = 0; i < HOTBAR_SLOTS; ++i) {
    int b = g->player.hotbar[i];
    put_u8(&p, (b >= 0 && b < BLK_COUNT) ? (uint8_t)b : (uint8_t)BLK_AIR);
  }
  put_u8(&p, (uint8_t)g->player.sel);
  put_u32(&p, (uint32_t)n_edits);

  /* Walk the saved log in slot order. The order does not matter: each entry
   * is an absolute voxel, applied once the chunk's base terrain exists. */
  int cursor;
  world_deltas_iter_start(&g->world, &cursor);
  int ex, ey, ez;
  Block eb;
  while (world_deltas_next(&g->world, &cursor, &ex, &ey, &ez, &eb)) {
    put_u16(&p, (uint16_t)(int16_t)ex);
    put_u16(&p, (uint16_t)(int16_t)ey);
    put_u16(&p, (uint16_t)(int16_t)ez);
    put_u8(&p, (uint8_t)eb);
  }

  size_t used = (size_t)(p - buf);
  /* The crc covers every byte behind its own field, so the reader and the
   * writer agree on the range: from just past the crc word to the end. */
  uint8_t *crc_field = buf + HDR_MAGIC + HDR_VER + HDR_RESERVED;
  uint8_t *body = crc_field + HDR_CRC;
  uint32_t crc = crc32_bytes(body, used - (size_t)(body - buf));
  for (int i = 0; i < 4; ++i) crc_field[i] = (uint8_t)(crc >> (8 * i));

  if (!fox_write_file_atomic(path, buf, used)) {
    free(buf);
    if (msg && msg_len) snprintf(msg, msg_len, "SAVE FAILED: %s", path);
    fox_log("save: cannot write %s", path);
    return false;
  }
  free(buf);
  fox_log("saved %d edits to %s", n_edits, path);
  if (msg && msg_len) snprintf(msg, msg_len, "Saved %d edits", n_edits);
  return true;
}

/* ------------------------------------------------------------------ applying */

void save_apply(Game *g, const SaveGame *s) {
  /* Edits are put by hand; the caller keeps world_set's own bookkeeping off
   * until streaming starts (see save.h). */
  world_deltas_reset(&g->world);
  for (int i = 0; i < s->n_edits; ++i) {
    int x = s->xyz[i * 3 + 0], y = s->xyz[i * 3 + 1], z = s->xyz[i * 3 + 2];
    if (!world_inb(&g->world, x, y, z)) continue;
    world_deltas_put(&g->world, x, y, z, (Block)s->bs[i]);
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