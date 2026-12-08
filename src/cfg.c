#include "cfg.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

Config cfg;
static char g_dir[512] = ".";

const WorldSpec *world_spec(WorldPreset p) {
  /* Not const: the custom row is the size the player dialled in on the New World
   * page. The shipped presets are never written to. Height is locked to
   * WORLD_HEIGHT for every world; the page only offers the footprint. */
  static WorldSpec specs[WP_COUNT] = {
      {"small", 96, WORLD_HEIGHT, 96, 72, 17, 9.0f, 6.0f, 0.17f},
      {"medium", 128, WORLD_HEIGHT, 128, 96, 22, 13.0f, 13.0f, 0.14f},
      {"large", 192, WORLD_HEIGHT, 192, 80, 22, 16.0f, 19.0f, 0.12f},
      {"custom", 128, WORLD_HEIGHT, 128, 96, 22, 13.0f, 13.0f, 0.14f},
      /* The experimental plane: the large preset's shape, walked as far as the
       * player goes. Never written to; nothing holds the whole plane at once. */
      {"experimental", EXPERIMENTAL_SIDE, WORLD_HEIGHT, EXPERIMENTAL_SIDE, 96, 22,
       16.0f, 19.0f, 0.12f},
  };
  return &specs[fox_clampi((int)p, 0, WP_COUNT - 1)];
}

void world_spec_clamp_custom(int *sx, int *sy, int *sz) {
  /* Sides snap down to whole chunks: a ragged edge column would generate and
   * mesh a partial chunk for nothing, and the mesher reads its neighbours. */
  if (*sx < CUSTOM_SIDE_MIN) *sx = CUSTOM_SIDE_MIN;
  if (*sx > CUSTOM_SIDE_MAX) *sx = CUSTOM_SIDE_MAX;
  *sx = (*sx / CUSTOM_STEP) * CUSTOM_STEP;
  if (*sz < CUSTOM_SIDE_MIN) *sz = CUSTOM_SIDE_MIN;
  if (*sz > CUSTOM_SIDE_MAX) *sz = CUSTOM_SIDE_MAX;
  *sz = (*sz / CUSTOM_STEP) * CUSTOM_STEP;
  *sy = WORLD_HEIGHT; /* height is locked; whatever arrives is overridden */
}

void world_spec_set_custom(int sx, int sy, int sz) {
  world_spec_clamp_custom(&sx, &sy, &sz);
  WorldSpec *c = (WorldSpec *)world_spec(WP_CUSTOM);
  c->sx = sx;
  c->sy = sy;
  c->sz = sz;
  c->view_dist = 96; /* the medium sight: a wide box is already a long walk */
  /* The water line rides along with the height, so a 32-tall world is not born
   * dry: the medium preset's line of 22 would flood only its lowest third. */
  c->water_y = (sy * 22) / 64;
  if (c->water_y < 6) c->water_y = 6;
}

void world_spec_custom(int *sx, int *sy, int *sz) {
  const WorldSpec *c = world_spec(WP_CUSTOM);
  *sx = c->sx;
  *sy = c->sy;
  *sz = c->sz;
}

WorldPreset world_preset_by_name(const char *name, WorldPreset fallback) {
  for (int i = 0; i < WP_COUNT; ++i)
    if (strcasecmp(name, world_spec((WorldPreset)i)->name) == 0) return (WorldPreset)i;
  return fallback;
}

static const char *const k_flee_names[FLEE_COUNT] = {"always", "running", "never"};

const char *flee_name(FleePolicy p) {
  return (p >= 0 && p < FLEE_COUNT) ? k_flee_names[p] : "?";
}

/* The page words the middle row in full; the file keeps the short token. */
static const char *const k_flee_labels[FLEE_COUNT] = {"ALWAYS", "WHEN RUNNING", "NEVER"};

const char *flee_label(FleePolicy p) {
  return (p >= 0 && p < FLEE_COUNT) ? k_flee_labels[p] : "?";
}

FleePolicy flee_by_name(const char *name, FleePolicy fallback) {
  /* The Settings page words the middle row WHEN RUNNING; the older file token
     standing, plus the two plain-language guesses a hand editor might reach
     for, mean the same thing, so all of them still load. */
  if (!strcasecmp(name, "standing") || !strcasecmp(name, "not_crouching") ||
      !strcasecmp(name, "when standing"))
    return FLEE_WHEN_RUNNING;
  for (int i = 0; i < FLEE_COUNT; ++i)
    if (strcasecmp(name, k_flee_names[i]) == 0) return (FleePolicy)i;
  return fallback;
}

static const char *const k_action_names[ACT_COUNT] = {
    "jump", "sneak", "break", "place", "fly", "view", "prev", "next", "menu", "help",
    "inventory", "pick", "quit",
};

const char *action_name(Action a) {
  return (a >= 0 && a < ACT_COUNT) ? k_action_names[a] : "?";
}

Action action_by_name(const char *name, Action fallback) {
  for (int i = 0; i < ACT_COUNT; ++i)
    if (strcasecmp(name, k_action_names[i]) == 0) return (Action)i;
  return fallback;
}

/* Controller button numbers are the SDL_GameControllerButton values and have been
 * stable since SDL 2.0.0; spelled out here so this file needs no SDL include. */
static const struct { const char *name; int id; } k_buttons[] = {
    {"a", 0},   {"b", 1},    {"x", 2},     {"y", 3},       {"back", 4},   {"select", 4},
    {"guide", 5}, {"start", 6}, {"l3", 7},  {"r3", 8},      {"l1", 9},     {"lb", 9},
    {"r1", 10},  {"rb", 10},  {"dpad_up", 11}, {"dpad_down", 12}, {"dpad_left", 13},
    {"dpad_right", 14}, {"none", -1},
};

static int button_by_name(const char *s) {
  for (size_t i = 0; i < sizeof(k_buttons) / sizeof(k_buttons[0]); ++i)
    if (strcasecmp(s, k_buttons[i].name) == 0) return k_buttons[i].id;
  return -2; /* unknown */
}

/* SDL keycodes: printable characters are ASCII; the rest use the SDLK_* numbers. */
static int key_by_name(const char *s) {
  if (!strcasecmp(s, "space")) return 32;
  if (!strcasecmp(s, "tab")) return 9;
  if (!strcasecmp(s, "enter")) return 13;
  if (!strcasecmp(s, "esc") || !strcasecmp(s, "escape")) return 27;
  if (!strcasecmp(s, "up")) return 0x40000052;
  if (!strcasecmp(s, "down")) return 0x40000051;
  if (!strcasecmp(s, "left")) return 0x40000050;
  if (!strcasecmp(s, "right")) return 0x4000004F;
  if (!strcasecmp(s, "lshift")) return 0x400000E1; /* SDLK_LSHIFT */
  if (!strcasecmp(s, "none")) return 0;
  if (s[0] && !s[1]) {
    unsigned char c = (unsigned char)s[0];
    if (c >= 'A' && c <= 'Z') c = (unsigned char)tolower(c);
    return c;
  }
  return -1;
}

void cfg_defaults(Config *c) {
  memset(c, 0, sizeof(*c));
  c->look_sens_x = 2.6f;
  c->look_sens_y = 2.2f;
  c->deadzone_move = 0.20f;
  c->deadzone_look = 0.18f;
  c->invert_y = false;
  c->invert_x = false;
  c->swap_sticks = false;
  c->dpad_look = false;
  c->sneak_hold = false;
  c->auto_jump = true;
  c->fov_deg = 72.0f;
  c->third_dist = 3.8f;
  c->third_height = 0.0f; /* 0 = the orbit sits at first-person eye height */
  c->preset = WP_MEDIUM;
  c->seed = 20231218u;
  c->animal_limit = ANIMAL_LIMIT_DEFAULT;
  c->animals_flee = FLEE_WHEN_RUNNING;
  c->fps_cap = 60;
  c->render_scale_pct = 100;
  c->view_dist = 0;
  c->day_night = true;
  c->day_length_sec = 360.0f;
  c->sound = true;
  c->volume_pct = 70;
  c->autosave_sec = 90;
  c->show_fps = true;

  for (int i = 0; i < ACT_COUNT; ++i) {
    c->binds[i].btn = -1;
    c->binds[i].btn2 = -1;
    c->binds[i].key = 0;
    c->binds[i].key2 = 0;
  }
  /* Shape of the handheld: the dig and build buttons go on the shoulders, because those
     are the two your index fingers already rest on while the thumbs do the walking and
     looking. Everything else sits on the face where a thumb can reach it mid-stride.
     The triggers and the stick clicks stay empty for a remap to fill. */
  c->binds[ACT_JUMP].btn = 0;   c->binds[ACT_JUMP].key = 32;      /* A / space */
  c->binds[ACT_SNEAK].btn = 1;  c->binds[ACT_SNEAK].key = 0x400000E1; /* B / left shift */
  c->binds[ACT_BREAK].btn = 10; c->binds[ACT_BREAK].key = 'e';    /* R1; mouse left too */
  c->binds[ACT_PLACE].btn = 9;  c->binds[ACT_PLACE].key = 'q';    /* L1; mouse right too */
  c->binds[ACT_FLY].btn = 3;    c->binds[ACT_FLY].key = 'f';      /* Y / f */
  c->binds[ACT_VIEW].btn = 4;   c->binds[ACT_VIEW].key = 'c';     /* SELECT / c */
  c->binds[ACT_PREV].btn = 13;  c->binds[ACT_PREV].key = 'z';     /* dpad: the block bar */
  c->binds[ACT_NEXT].btn = 14;  c->binds[ACT_NEXT].key = 'v';
  c->binds[ACT_MENU].btn = 6;   c->binds[ACT_MENU].key = 27;      /* START / esc */
  c->binds[ACT_HELP].btn = 7;   c->binds[ACT_HELP].key = 'h';     /* L3 stick click */
  c->binds[ACT_INVENTORY].btn = 2; c->binds[ACT_INVENTORY].key = 'i'; /* X / i */
  c->binds[ACT_QUIT].key = 'x';   /* keyboard only; device quits from the menu */
}

static char *trim(char *s) {
  while (*s && isspace((unsigned char)*s)) s++;
  char *end = s + strlen(s);
  while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';
  return s;
}

static bool parse_bool(const char *v, bool fallback) {
  if (!strcasecmp(v, "1") || !strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcasecmp(v, "on")) return true;
  if (!strcasecmp(v, "0") || !strcasecmp(v, "false") || !strcasecmp(v, "no") || !strcasecmp(v, "off")) return false;
  return fallback;
}

bool cfg_load(Config *c, const char *path) {
  size_t len = 0;
  char *text = fox_read_file(path, &len);
  if (!text) return false;

  int applied = 0;
  for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
    char *hash = strchr(line, '#');
    if (hash) *hash = '\0';
    char *eq = strchr(line, '=');
    if (!eq) continue;
    *eq = '\0';
    char *key = trim(line);
    char *val = trim(eq + 1);
    if (!*key) continue;

    /* action_<name> keys are handled specially: action_jump = X, R1 */
    if (!strncmp(key, "action_", 7)) {
      Action a = action_by_name(key + 7, ACT_COUNT);
      if (a == ACT_COUNT) continue;
      char *save = NULL;
      /* Buttons fill the two button slots and keys fill the two key slots, each in the
         order they appear. Counting them together meant "e, R1" put the key where the
         second button belongs and left the rest of that line's meaning to chance. */
      int nbtn = 0, nkey = 0;
      for (char *tok = strtok_r(val, ", ", &save); tok; tok = strtok_r(NULL, ", ", &save)) {
        int b = button_by_name(tok);
        if (b >= -1) {
          if (nbtn == 0) c->binds[a].btn = b; else if (nbtn == 1) c->binds[a].btn2 = b;
          nbtn++;
          continue;
        }
        int k = key_by_name(tok);
        if (k >= 0) {
          if (nkey == 0) c->binds[a].key = k; else c->binds[a].key2 = k;
          nkey++;
        }
      }
      applied++;
      continue;
    }

    if (!strcmp(key, "look_sens_x")) c->look_sens_x = (float)atof(val);
    else if (!strcmp(key, "look_sens_y")) c->look_sens_y = (float)atof(val);
    else if (!strcmp(key, "deadzone_move")) c->deadzone_move = (float)atof(val);
    else if (!strcmp(key, "deadzone_look")) c->deadzone_look = (float)atof(val);
    else if (!strcmp(key, "invert_y")) c->invert_y = parse_bool(val, c->invert_y);
    else if (!strcmp(key, "invert_x")) c->invert_x = parse_bool(val, c->invert_x);
    else if (!strcmp(key, "swap_sticks")) c->swap_sticks = parse_bool(val, c->swap_sticks);
    else if (!strcmp(key, "dpad_look")) c->dpad_look = parse_bool(val, c->dpad_look);
    else if (!strcmp(key, "sneak_hold")) c->sneak_hold = parse_bool(val, c->sneak_hold);
    else if (!strcmp(key, "auto_jump")) c->auto_jump = parse_bool(val, c->auto_jump);
    else if (!strcmp(key, "fov")) c->fov_deg = (float)atof(val);
    else if (!strcmp(key, "third_dist")) c->third_dist = (float)atof(val);
    else if (!strcmp(key, "third_height")) c->third_height = (float)atof(val);
    else if (!strcmp(key, "world")) c->preset = world_preset_by_name(val, c->preset);
    else if (!strcmp(key, "seed")) c->seed = (uint32_t)strtoul(val, NULL, 10);
    else if (!strcmp(key, "animals"))
      c->animal_limit = fox_clampi(atoi(val), ANIMAL_LIMIT_MIN, ANIMAL_LIMIT_MAX);
    else if (!strcmp(key, "animals_flee"))
      c->animals_flee = flee_by_name(val, c->animals_flee);
    else if (!strcmp(key, "fps_cap")) c->fps_cap = fox_clampi(atoi(val), 0, 240);
    else if (!strcmp(key, "render_scale")) c->render_scale_pct = fox_clampi(atoi(val), 40, 100);
    else if (!strcmp(key, "view_distance")) c->view_dist = fox_clampi(atoi(val), 0, 256);
    else if (!strcmp(key, "day_night")) c->day_night = parse_bool(val, c->day_night);
    else if (!strcmp(key, "day_length")) c->day_length_sec = (float)atof(val);
    else if (!strcmp(key, "sound")) c->sound = parse_bool(val, c->sound);
    else if (!strcmp(key, "volume")) c->volume_pct = fox_clampi(atoi(val), 0, 100);
    else if (!strcmp(key, "autosave")) c->autosave_sec = fox_clampi(atoi(val), 0, 3600);
    else if (!strcmp(key, "show_fps")) c->show_fps = parse_bool(val, c->show_fps);
    else continue;
    applied++;
  }
  /* One-time nudge: the hip-height orbit framed the fox's rear end, and the
     first fix arched the camera above the head. Both collapse to a level orbit
     at first-person height; anyone who typed a value on purpose can retune it
     after this boot. */
  if ((c->third_dist == 2.6f && c->third_height == 0.5f) ||
      (c->third_dist == 3.8f && c->third_height == 1.1f)) {
    c->third_dist = 3.8f;
    c->third_height = 0.0f;
  }
  free(text);
  fox_log("cfg: %s applied (%d options)", path, applied);
  return true;
}

bool cfg_write_template(const char *path) {
  static const char *tpl =
      "# CuteCraft settings - edit here, or in game under SETTINGS.\n"
      "# Lines starting with # are comments. Missing entries keep the default.\n"
      "\n"
      "# Look speed in radians per second at full stick deflection.\n"
      "look_sens_x = 2.6\n"
      "look_sens_y = 2.2\n"
      "deadzone_move = 0.20\n"
      "deadzone_look = 0.18\n"
      "invert_y = 0\n"
      "invert_x = 0\n"
      "swap_sticks = 0\n"
      "dpad_look = 0\n"
      "# sneak_hold 1 crouches only while the button is held; 0 makes one press toggle it.\n"
      "sneak_hold = 0\n"
      "# auto_jump 1 walks up a full-block step without pressing jump; 0 makes you jump.\n"
      "# Half-block steps (slabs, stairways) are walkable either way.\n"
      "auto_jump = 1\n"
      "\n"
      "fov = 72\n"
      "third_dist = 3.8\n"
      "third_height = 0\n"
      "\n"
      "# world = small | medium | large   (new worlds only, saved worlds keep their size)\n"
      "world = medium\n"
      "seed = 20231218\n"
      "\n"
      "# animals = how many creatures the world keeps near you, 0 to 50. 0 is an empty world.\n"
      "# animals_flee = always | running | never.  running means crouch and they let you walk\n"
      "# up to them to look.  (older files used 'standing', which still loads.)\n"
      "animals = 14\n"
      "animals_flee = running\n"
      "\n"
      "# fps_cap 0 = uncapped. render_scale 50 renders at half resolution and upscales.\n"
      "# view_distance 0 = use the preset default.\n"
      "fps_cap = 60\n"
      "render_scale = 100\n"
      "view_distance = 0\n"
      "\n"
      "day_night = 1\n"
      "day_length = 360\n"
      "sound = 1\n"
      "volume = 70\n"
      "autosave = 90\n"
      "show_fps = 1\n"
      "\n"
      "# Controls. Buttons: a b x y l1 r1 l3 r3 start back guide dpad_up dpad_down dpad_left dpad_right\n"
      "# Keys: single characters, or space tab enter esc up down left right none\n"
      "# A mouse digs with the left button and builds with the right, always, whatever is set here.\n"
      "action_jump = A, space\n"
      "action_sneak = B, lshift\n"
      "action_break = R1, e\n"
      "action_place = L1, q\n"
      "action_fly = Y, f\n"
      "action_view = SELECT, c\n"
      "action_prev = dpad_left, z\n"
      "action_next = dpad_right, v\n"
      "action_menu = START, esc\n"
      "action_help = L3, h\n"
      "action_inventory = X, i\n"
      "action_quit = none\n";
  return fox_write_file_atomic(path, tpl, strlen(tpl));
}

/* ------------------------------------------------------- settings-page names */

/* The parser's tables turned around. The first spelling of an id wins, so the
 * page shows "back" where the file accepts both "back" and "select". */
const char *button_name(int id) {
  if (id < 0) return "none";
  for (size_t i = 0; i < sizeof(k_buttons) / sizeof(k_buttons[0]); ++i)
    if (k_buttons[i].id == id) return k_buttons[i].name;
  return "?";
}

void key_label(int sym, char *buf, size_t len) {
  static const struct { int sym; const char *name; } k_named[] = {
      {0, "none"},   {9, "tab"},    {13, "enter"}, {27, "esc"},  {32, "space"},
      {0x4000004F, "right"}, {0x40000050, "left"}, {0x40000051, "down"},
      {0x40000052, "up"},   {0x400000E1, "lshift"},
  };
  for (size_t i = 0; i < sizeof(k_named) / sizeof(k_named[0]); ++i)
    if (k_named[i].sym == sym) {
      snprintf(buf, len, "%s", k_named[i].name);
      return;
    }
  /* Printable ASCII is the character itself; the parser lowercases what it reads,
   * so anything not down here was never bindable in the first place. */
  if (sym >= '!' && sym <= '~' && sym != '\\' && sym != '\'')
    snprintf(buf, len, "%c", (char)sym);
  else
    snprintf(buf, len, "?");
}

void cfg_bind_label(const Bind *b, char *buf, size_t len) {
  char toks[4][16];
  int nt = 0;
  if (b->btn >= 0) snprintf(toks[nt++], sizeof(toks[0]), "%s", button_name(b->btn));
  if (b->btn2 >= 0 && b->btn2 != b->btn)
    snprintf(toks[nt++], sizeof(toks[0]), "%s", button_name(b->btn2));
  if (b->key) {
    char k[16];
    key_label(b->key, k, sizeof(k));
    if (strcmp(k, "none") != 0) snprintf(toks[nt++], sizeof(toks[0]), "%s", k);
  }
  if (b->key2) {
    char k[16];
    key_label(b->key2, k, sizeof(k));
    if (strcmp(k, "none") != 0) snprintf(toks[nt++], sizeof(toks[0]), "%s", k);
  }
  buf[0] = '\0';
  if (nt == 0) {
    snprintf(buf, len, "none");
    return;
  }
  for (int i = 0; i < nt; ++i) {
    if (i) strncat(buf, ", ", len - strlen(buf) - 1);
    strncat(buf, toks[i], len - strlen(buf) - 1);
  }
}

/* Writes the live config back out in the template's shape and order, so the file
 * a hand-edit started with is the file the Settings page leaves behind. Called
 * after every change on the page: a wrong tap must not survive a reboot.
 * Binds are written in the template's token order (buttons then keys); the page
 * can only ever set a real button or a real key, so a slot the file leaves out
 * is always one the defaults already describe. */
bool cfg_save(const Config *c, const char *path) {
  static char buf[4096];
  int n = 0;
#define APPEND(...) n += snprintf(buf + n, sizeof(buf) - (size_t)n, __VA_ARGS__)
  APPEND("# CuteCraft settings - edited in game under SETTINGS, saved on every change.\n"
         "# Lines starting with # are comments. Missing entries keep the default.\n"
         "\n"
         "look_sens_x = %g\n"
         "look_sens_y = %g\n"
         "deadzone_move = %g\n"
         "deadzone_look = %g\n"
         "invert_y = %d\n"
         "invert_x = %d\n"
         "swap_sticks = %d\n"
         "dpad_look = %d\n"
         "sneak_hold = %d\n"
         "auto_jump = %d\n"
         "\n"
         "fov = %g\n"
         "third_dist = %g\n"
         "third_height = %g\n"
         "\n"
         "world = %s\n"
         "seed = %u\n"
         "\n"
         "animals = %d\n"
         "animals_flee = %s\n"
         "\n"
         "fps_cap = %d\n"
         "render_scale = %d\n"
         "view_distance = %d\n"
         "\n"
         "day_night = %d\n"
         "day_length = %g\n"
         "sound = %d\n"
         "volume = %d\n"
         "autosave = %d\n"
         "show_fps = %d\n",
         c->look_sens_x, c->look_sens_y, c->deadzone_move, c->deadzone_look, c->invert_y,
         c->invert_x, c->swap_sticks, c->dpad_look, c->sneak_hold, c->auto_jump, c->fov_deg,
         c->third_dist,
         c->third_height,
         world_spec(c->preset)->name, c->seed, c->animal_limit, flee_name(c->animals_flee),
         c->fps_cap, c->render_scale_pct, c->view_dist, c->day_night, c->day_length_sec, c->sound,
         c->volume_pct, c->autosave_sec, c->show_fps);
  for (int a = 0; a < ACT_COUNT; ++a) {
    char label[64];
    cfg_bind_label(&c->binds[a], label, sizeof(label));
    APPEND("\naction_%s = %s", action_name((Action)a), label);
  }
  APPEND("\n");
#undef APPEND
  return fox_write_file_atomic(path, buf, (size_t)n);
}

const char *cfg_data_dir(void) { return g_dir; }

void cfg_set_data_dir(const char *dir) {
  if (!dir || !*dir) return;
  snprintf(g_dir, sizeof(g_dir), "%s", dir);
}
