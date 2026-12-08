/* CuteCraft - the herds.
 *
 * No pathfinding, no heap, no full-world scans: each animal is a few floats
 * that follow the same three rules every sim step (gravity + ground snap,
 * steer by testing the block in front, run from the player), and the pool is
 * topped up with two spawn/despawn probes per frame.
 */
#include "animals.h"
#include "atlas.h"
#include "cfg.h"
#include "util.h"

#include <math.h>
#include <string.h>

/* ------------------------------------------------------------------ tuning */

#define A_GRAVITY 22.0f   /* blocks/s^2, gentler than the player's fall      */
#define A_MAX_FALL 34.0f
#define A_FLEE_TIME 1.6f  /* how long a scare keeps them running             */
#define A_FLEE_NEAR 5.0f  /* they bolt when you get this close               */
#define A_FLEE_HYST 7.0f  /* ...and stay spooked until you are this far away */
#define A_DESPAWN_D 64.0f /* beyond this from the player a herd member goes  */
#define A_MIN_SPAWN_D 12.0f
#define A_MIN_GAP 2.5f    /* herd members will not spawn closer than this */
#define A_MAX_SPAWN_D 38.0f
#define A_HEAD_ROOM 2     /* clear blocks needed above the surface           */
#define A_PROBE_D 0.55f   /* how far ahead of the nose a block is tested     */
#define A_CHECK_PERIOD (1.0f / 30.0f) /* two spawn/despawn probes per second */

/* How often each species shows up: rabbits and chickens everywhere, deer rare. */
typedef struct {
  float walk, flee; /* preferred speeds, blocks/s   */
  float stride;     /* leg cycles per block travelled */
  float graze;      /* head pitch while feeding, radians */
  float scale_lo, scale_hi;
} AnimalKind;

static const AnimalKind k_kind[SPECIES_COUNT] = {
    {/* rabbit   */ 2.3f, 5.2f, 3.1f, 0.00f, 0.88f, 1.06f},
    {/* chicken  */ 1.5f, 4.0f, 3.6f, 0.55f, 0.90f, 1.04f},
    {/* deer     */ 2.1f, 5.6f, 1.7f, 0.85f, 0.94f, 1.10f},
    {/* fox      */ 2.9f, 6.0f, 2.6f, 0.35f, 0.92f, 1.06f},
    {/* boar     */ 1.8f, 4.6f, 2.2f, 0.50f, 0.95f, 1.15f},
    {/* wolf     */ 2.6f, 6.2f, 2.4f, 0.20f, 0.95f, 1.10f},
    {/* duck     */ 1.4f, 3.6f, 3.4f, 0.40f, 0.90f, 1.05f},
    {/* eagle    */ 1.6f, 3.0f, 2.8f, 0.30f, 1.00f, 1.20f},
    {/* fish     */ 1.2f, 3.4f, 4.0f, 0.00f, 0.70f, 1.00f},
    {/* turtle   */ 0.7f, 1.6f, 2.4f, 0.30f, 0.90f, 1.10f},
    {/* panda    */ 1.5f, 3.8f, 2.0f, 0.90f, 0.95f, 1.15f},
    {/* axolotl  */ 0.8f, 2.2f, 3.0f, 0.00f, 0.70f, 0.95f},
    {/* tiger    */ 2.4f, 6.4f, 2.2f, 0.20f, 0.95f, 1.15f},
    {/* w.tiger  */ 2.4f, 6.4f, 2.2f, 0.20f, 0.95f, 1.15f},
};

/* ------------------------------------------------------------------ helpers */

static float wrap_yaw(float y) {
  while (y > 3.14159265f) y -= 6.2831853f;
  while (y < -3.14159265f) y += 6.2831853f;
  return y;
}

/* Small creatures squeeze between blocks that would stop the player, so the
 * box is sized from the animal rather than reusing P_HALF_W / P_HEIGHT. */
static bool kind_blocked(const World *w, vec3 p, float hw, float hgt) {
  int x0 = (int)floorf(p.x - hw + 0.01f), x1 = (int)floorf(p.x + hw - 0.01f);
  int z0 = (int)floorf(p.z - hw + 0.01f), z1 = (int)floorf(p.z + hw - 0.01f);
  int y0 = (int)floorf(p.y + 0.01f), y1 = (int)floorf(p.y + hgt - 0.01f);
  for (int y = y0; y <= y1; ++y)
    for (int z = z0; z <= z1; ++z)
      for (int x = x0; x <= x1; ++x)
        if (world_solid_at(w, x, y, z)) return true;
  return false;
}

static float kind_height(Species s) {
  switch (s) {
    case SPECIES_DEER: return 1.05f;
    case SPECIES_FOX: return 0.72f;
    case SPECIES_BOAR: return 0.68f;
    case SPECIES_WOLF: return 0.78f;
    case SPECIES_PANDA: return 0.75f;
    case SPECIES_TIGER: return 0.85f;
    case SPECIES_WHITE_TIGER: return 0.85f;
    case SPECIES_DUCK: return 0.55f;
    case SPECIES_EAGLE: return 0.62f;
    default: return 0.52f;
  }
}

static float kind_hw(Species s) {
  switch (s) {
    case SPECIES_DEER: return 0.24f;
    case SPECIES_FOX: return 0.20f;
    case SPECIES_BOAR: return 0.20f;
    case SPECIES_WOLF: return 0.20f;
    case SPECIES_PANDA: return 0.22f;
    case SPECIES_TIGER: return 0.22f;
    case SPECIES_WHITE_TIGER: return 0.22f;
    default: return 0.16f;
  }
}

/* Depth of standing water above the ground under this column, 0 when dry. */
static int water_depth(const World *w, int x, int y, int z) {
  int d = 0;
  while (d < 4 && world_get(w, x, y + d, z) == BLK_WATER) ++d;
  return d;
}

/* Topmost walkable surface at or below from_y: solid, not a leaf, dry, with
 * head room and no water pooling on it. Returns -1 when there is none. */
static int stand_top_below(const World *w, int x, int z, int from_y) {
  for (int y = from_y; y >= 1; --y) {
    Block b = world_get(w, x, y, z);
    if (!k_blocks[b].solid || b == BLK_LEAVES) continue;
    for (int k = 1; k <= A_HEAD_ROOM; ++k) {
      Block a = world_get(w, x, y + k, z);
      if (k_blocks[a].solid || a == BLK_WATER) return -1;
    }
    if (water_depth(w, x, y + 1, z) > 0) return -1;
    return y;
  }
  return -1;
}

/* ------------------------------------------------------------------- birds */

static bool is_bird(Species s) { return s == SPECIES_DUCK || s == SPECIES_EAGLE; }
static bool is_swim(Species s) {
  return s == SPECIES_FISH || s == SPECIES_TURTLE || s == SPECIES_AXOLOTL;
}

static float bird_alt(Species s) { return s == SPECIES_EAGLE ? 5.0f : 2.5f; }
static float bird_fly_speed(Species s) { return s == SPECIES_EAGLE ? 6.5f : 4.5f; }
static float bird_flight_time(Species s) { return s == SPECIES_EAGLE ? 3.5f : 2.2f; }

/* Airborne: cruise at the flight altitude, climb over anything in the nose,
 * and hand over to the landing state when the flight timer runs out. */
static void bird_fly(Animal *a, const World *w, float dt) {
  a->state_t -= dt;
  a->yaw = wrap_yaw(a->yaw + wrap_yaw(a->heading - a->yaw) * fox_minf(1.0f, dt * 3.0f));
  float spd = bird_fly_speed(a->species);
  float nx = a->pos.x - sinf(a->yaw) * spd * dt;
  float nz = a->pos.z - cosf(a->yaw) * spd * dt;
  if (nx > 1.5f && nx < w->spec->sx - 1.5f && nz > 1.5f && nz < w->spec->sz - 1.5f) {
    a->pos.x = nx;
    a->pos.z = nz;
  } else {
    a->heading += 2.0f; /* the world edge is in the way: swing around */
  }
  float target = a->fly_y;
  if (world_solid_at(w, (int)floorf(a->pos.x), (int)floorf(a->pos.y + 0.4f), (int)floorf(a->pos.z)))
    target = a->pos.y + 1.5f; /* a hill in the way: climb over it */
  a->pos.y += fox_clampf(target - a->pos.y, -3.0f * dt, 3.0f * dt);
  a->phase += dt * 9.0f; /* the flap term in the bird rigs reads this */
  a->speed01 = 1.0f;
  a->head_pitch = 0.0f;
  if (a->state_t <= 0.0f) a->state = ASTATE_LAND;
}

/* Coming down: sink until the feet meet dry ground, or the water surface for
 * a duck that finds a lake under it. */
static void bird_land(Animal *a, const World *w, float dt) {
  a->pos.y -= 4.0f * dt;
  int gx = (int)floorf(a->pos.x), gz = (int)floorf(a->pos.z);
  int g = stand_top_below(w, gx, gz, (int)floorf(a->pos.y) + 1);
  bool on_water = water_depth(w, gx, (int)floorf(a->pos.y), gz) > 0 &&
                  a->pos.y <= w->water_y + 1.05f;
  bool landed = false;
  if (g >= 0 && a->pos.y <= g + 1.0f) {
    a->pos.y = g + 1.0f;
    landed = true;
  } else if (on_water) {
    a->pos.y = w->water_y + 1.02f;
    landed = true;
  } else if (a->pos.y <= 1.0f) {
    a->pos.y = 1.0f;
    landed = true;
  }
  if (landed) {
    a->state = ASTATE_WALK;
    a->state_t = 0.0f;
    a->vy = 0.0f;
    a->on_ground = true;
  }
}

/* The surface we want an animal to stand on: grass-ish and dry. Sand at the
 * pond edge is allowed so beaches get ducks, snow is taiga pasture and stone
 * is the highlands' bare floor. */
static bool ground_is_grassy(Block b) {
  return b == BLK_GRASS || b == BLK_SAND || b == BLK_DIRT || b == BLK_SNOW || b == BLK_STONE;
}

/* What each climate's bag holds. An empty bag means nothing walks there -
 * the desert stays empty - and the ocean is drawn by the swim branch, since
 * its residents never touch ground. */
typedef struct {
  Species sp;
  int n;
} BagEntry;

#define A_BAG_MAX 4 /* the largest bag below holds four entries */

static const BagEntry k_bag[BI_COUNT][A_BAG_MAX] = {
    [BI_OCEAN] = {{SPECIES_FISH, 3}, {SPECIES_AXOLOTL, 2}, {SPECIES_TURTLE, 2}},
    [BI_BEACH] = {{SPECIES_DUCK, 3}},
    [BI_DESERT] = {{SPECIES_COUNT, 0}},
    [BI_SAVANNA] = {{SPECIES_DEER, 2}, {SPECIES_RABBIT, 3}, {SPECIES_CHICKEN, 2}},
    [BI_PLAINS] = {{SPECIES_RABBIT, 3}, {SPECIES_CHICKEN, 3}, {SPECIES_DEER, 2}},
    [BI_FOREST] = {{SPECIES_RABBIT, 4}, {SPECIES_CHICKEN, 3}, {SPECIES_DEER, 3}, {SPECIES_BOAR, 2}},
    [BI_JUNGLE] = {{SPECIES_PANDA, 3}, {SPECIES_TIGER, 2}, {SPECIES_WHITE_TIGER, 1}},
    [BI_TAIGA] = {{SPECIES_FOX, 4}, {SPECIES_WOLF, 2}},
    [BI_HIGHLANDS] = {{SPECIES_EAGLE, 2}},
};

static int bag_total(const BagEntry *bag) {
  int total = 0;
  for (int i = 0; i < A_BAG_MAX; ++i) total += bag[i].n;
  return total;
}

static Species bag_pick(Biome bi, FoxRng *rng) {
  const BagEntry *bag = k_bag[bi];
  int total = bag_total(bag);
  if (total == 0) return SPECIES_COUNT;
  int r = rng_below(rng, total);
  for (int i = 0; i < A_BAG_MAX; ++i) {
    r -= bag[i].n;
    if (r < 0) return bag[i].sp;
  }
  return SPECIES_COUNT;
}

/* ------------------------------------------------------------------- spawn */

static Animal *herd_free_slot(Herd *h) {
  for (int i = 0; i < ANIMAL_POOL; ++i)
    if (!h->list[i].active) return &h->list[i];
  return NULL;
}

/* Swimmers live in the lakes: a column of water at least two deep with solid
 * ground under it. Returns the depth the creature holds, or -1 when the
 * column is not lake. */
static float swim_cruise(const World *w, int x, int z) {
  if (world_get(w, x, w->water_y, z) != BLK_WATER) return -1.0f;
  if (world_get(w, x, w->water_y - 1, z) != BLK_WATER) return -1.0f;
  if (!k_blocks[world_get(w, x, w->water_y - 2, z)].solid) return -1.0f;
  return (float)w->water_y + 0.3f;
}

/* What the herd tries to place at a column: the ocean gives its swimmers,
 * any lake deep enough gives fish or axolotls, and dry land gives whatever
 * the climate's bag holds - which may be nothing at all. */
static Species species_for(const World *w, Biome bi, int x, int z, FoxRng *rng) {
  if (bi == BI_OCEAN) return bag_pick(BI_OCEAN, rng);
  if (swim_cruise(w, x, z) >= 0.0f && rng_below(rng, 3) == 0)
    return (rng_below(rng, 2) == 0) ? SPECIES_FISH : SPECIES_AXOLOTL;
  return bag_pick(bi, rng);
}

/* One attempt at a spot in the ring around the player. Cheap: two noise
 * calls plus a handful of block queries, and it gives up fast. */
static bool herd_try_spawn(Herd *h, const World *w, const Player *p) {
  Animal *a = herd_free_slot(h);
  if (!a) return false;

  /* Spawn in a ring around the player, biased toward where they are looking:
   * a herd that only ever appears behind you is a herd nobody sees. The walk
   * direction for a heading h is (-sin h, -cos h), hence atan2 below. */
  float ang = atan2f(-cosf(p->yaw), -sinf(p->yaw)) + rng_range(&h->rng, -1.35f, 1.35f);
  float dist = rng_range(&h->rng, A_MIN_SPAWN_D, A_MAX_SPAWN_D);
  int x = (int)(p->pos.x + cosf(ang) * dist);
  int z = (int)(p->pos.z + sinf(ang) * dist);
  if (x < 2 || z < 2 || x > w->spec->sx - 3 || z > w->spec->sz - 3) return false;

  /* The ring can reach chunks the streaming thread has not filled yet. Ask
   * for the deterministic terrain top instead of reading empty voxels, then
   * only accept it once the chunk is actually there to stand on. */
  int guess = world_surface_y(w, x, z);
  int cx = x / CHUNK_XZ, cz = z / CHUNK_XZ;
  if (!world_chunk_ready(w, cx, cz)) return false;

  /* The climate at this column decides who may live here: a desert draws
   * nothing, a taiga draws foxes and wolves, the ocean draws swimmers. */
  Biome bi = world_biome_at(w, x, z);
  Species sp = species_for(w, bi, x, z, &h->rng);
  if (sp == SPECIES_COUNT) return false;
  vec3 feet;
  if (is_swim(sp)) {
    /* fish, turtles and axolotls only appear where there is lake to swim in */
    float cruise = swim_cruise(w, x, z);
    if (cruise < 0.0f) return false;
    feet = v3(x + 0.5f, cruise, z + 0.5f);
  } else {
    int top = stand_top_below(w, x, z, fox_clampi(guess + 2, 1, w->height - 1));
    if (top < 0) return false;
    if (top + 1 <= w->water_y) return false; /* a pond floor is not a meadow */
    if (!ground_is_grassy(world_get(w, x, top, z))) return false;
    feet = v3(x + 0.5f, (float)(top + 1), z + 0.5f);
    if (kind_blocked(w, feet, kind_hw(sp), kind_height(sp))) return false;
  }
  const AnimalKind *k = &k_kind[sp];
  /* never drop one on top of the player or another animal */
  float dxp = feet.x - p->pos.x, dzp = feet.z - p->pos.z;
  if (dxp * dxp + dzp * dzp < A_MIN_SPAWN_D * A_MIN_SPAWN_D) return false;
  for (int i = 0; i < ANIMAL_POOL; ++i) {
    if (!h->list[i].active) continue;
    float dx = h->list[i].pos.x - feet.x, dz = h->list[i].pos.z - feet.z;
    if (dx * dx + dz * dz < A_MIN_GAP * A_MIN_GAP) return false;
  }

  memset(a, 0, sizeof(*a));
  a->active = true;
  a->species = sp;
  a->pos = feet;
  a->prev = feet;
  a->heading = rng_float(&h->rng) * 6.2831853f;
  a->yaw = a->heading;
  a->state = (rng_below(&h->rng, 3) == 0) ? ASTATE_IDLE : ASTATE_WALK;
  a->state_t = rng_range(&h->rng, 1.2f, 4.0f);
  a->scale = rng_range(&h->rng, k->scale_lo, k->scale_hi);
  a->salt = rng_next(&h->rng) | 1u;
  h->spawns++;
  return true;
}

/* ------------------------------------------------------------------ per-animal */

/* Turn by the shortest route so they never spin the long way round. */
static float turn_toward(float cur, float want, float max_step) {
  float d = wrap_yaw(want - cur);
  if (d > max_step) d = max_step;
  if (d < -max_step) d = -max_step;
  return wrap_yaw(cur + d);
}

/* Pick a heading that is not into water, off a cliff or into a wall. Three
 * candidate directions before an animal just gives up and stands still. */
static float steer_heading(const World *w, const Animal *a, float want) {
  float hw = kind_hw(a->species);
  int feet_y = (int)floorf(a->pos.y);
  for (int t = 0; t < 3; ++t) {
    float cand = wrap_yaw(want + (t == 0 ? 0.0f : (t == 1 ? 1.5708f : -1.5708f)));
    float fx = a->pos.x + -sinf(cand) * A_PROBE_D; /* rig forward is -z at yaw 0 */
    float fz = a->pos.z + -cosf(cand) * A_PROBE_D;
    int bx = (int)floorf(fx), bz = (int)floorf(fz);
    if (bx < 1 || bz < 1 || bx > w->spec->sx - 2 || bz > w->spec->sz - 2) continue;
    int top = stand_top_below(w, bx, bz, feet_y + 1);
    if (top < 0) continue;                             /* wall, or no floor to walk onto */
    if (top > feet_y + 1) continue;                    /* a two-block cliff is not a step */
    if (top < feet_y - 1) continue;                    /* ledge: they will not walk off it */
    if (water_depth(w, bx, top + 1, bz) > 1) continue;   /* deeper than a block: turn away */
    vec3 probe = v3(fx, (float)top + 1.0f, fz);
    if (kind_blocked(w, probe, hw, kind_height(a->species))) continue;
    return cand;
  }
  return wrap_yaw(want + 2.4f); /* nothing worked: wander back the other way */
}

static void swim_update(Herd *h, const World *w, const Player *p, Animal *a, float dt) {
  const AnimalKind *k = &k_kind[a->species];
  a->state_t -= dt;

  /* same threat rules as the land animals: a spooked fish darts */
  bool shy = (h->flee_policy == FLEE_ALWAYS) ||
             (h->flee_policy == FLEE_WHEN_RUNNING && !p->sneak);
  float dxp = p->pos.x - a->pos.x, dzp = p->pos.z - a->pos.z;
  float dp2 = dxp * dxp + dzp * dzp;
  bool close_now = shy && dp2 < A_FLEE_NEAR * A_FLEE_NEAR;
  bool still_spooked =
      shy && dp2 < A_FLEE_HYST * A_FLEE_HYST && a->state == ASTATE_FLEE;

  if (close_now || still_spooked) {
    if (a->state != ASTATE_FLEE) a->state_t = A_FLEE_TIME;
    a->state = ASTATE_FLEE;
    a->heading = atan2f(-dzp, -dxp);
  } else if (a->state == ASTATE_FLEE && a->state_t <= 0.0f) {
    a->state = ASTATE_WALK;
    a->state_t = rng_range(&h->rng, 2.0f, 5.0f);
  } else if (a->state_t <= 0.0f) {
    a->state = (rng_below(&h->rng, 4) == 0) ? ASTATE_IDLE : ASTATE_WALK;
    a->heading = rng_float(&h->rng) * 6.2831853f;
    a->state_t = rng_range(&h->rng, 2.0f, 6.0f);
  }

  bool moving = (a->state == ASTATE_WALK || a->state == ASTATE_FLEE);
  float want = moving ? ((a->state == ASTATE_FLEE) ? k->flee : k->walk) : 0.0f;
  float cur = a->speed + (want - a->speed) * fox_clampf(5.0f * dt, 0.0f, 1.0f);

  /* keep to the lake: probe ahead, turn away from any shore or shallows */
  float want_h = a->heading;
  if (moving) {
    for (int t = 0; t < 3; ++t) {
      float cand = wrap_yaw(a->heading + (t == 0 ? 0.0f : (t == 1 ? 1.5708f : -1.5708f)));
      int bx = (int)floorf(a->pos.x - sinf(cand) * 0.7f);
      int bz = (int)floorf(a->pos.z - cosf(cand) * 0.7f);
      if (bx < 1 || bz < 1 || bx > w->spec->sx - 2 || bz > w->spec->sz - 2) continue;
      if (swim_cruise(w, bx, bz) < 0.0f) continue;
      want_h = cand;
      break;
    }
    a->heading = want_h;
  }
  a->yaw = turn_toward(a->yaw, want_h, 3.0f * dt);

  vec3 np = a->pos;
  np.x += -sinf(a->yaw) * cur * dt;
  np.z += -cosf(a->yaw) * cur * dt;
  int bx = (int)floorf(np.x), bz = (int)floorf(np.z);
  float cruise = swim_cruise(w, bx, bz);
  if (cruise < 0.0f) {
    /* the lake ended under the nose: hold position and turn back */
    np.x = a->pos.x;
    np.z = a->pos.z;
    a->heading = wrap_yaw(a->heading + 2.1f);
    cur *= 0.3f;
    cruise = swim_cruise(w, (int)floorf(a->pos.x), (int)floorf(a->pos.z));
  }
  /* hold the cruise depth with a slow bob; no gravity, no falling */
  float target = (cruise >= 0.0f) ? cruise : (float)w->water_y + 0.3f;
  target += sinf(a->phase * 1.3f) * 0.05f;
  np.y += (target - np.y) * fox_clampf(2.0f * dt, 0.0f, 1.0f);
  np.x = fox_clampf(np.x, 1.5f, (float)w->spec->sx - 1.5f);
  np.z = fox_clampf(np.z, 1.5f, (float)w->spec->sz - 1.5f);

  a->prev = a->pos;
  a->pos = np;
  a->speed = cur;
  a->speed01 = fox_clampf(cur / fox_maxf(0.2f, k->walk), 0.0f, 1.6f);
  a->phase += cur * dt * k->stride;
  if (a->phase > 1000.0f) a->phase -= 1000.0f;
  a->head_pitch = 0.0f;
}

static void animal_update(Herd *h, const World *w, const Player *p, Animal *a, float dt) {
  /* swimmers never touch the ground machine: they live in the water column */
  if (is_swim(a->species)) {
    swim_update(h, w, p, a, dt);
    return;
  }
  const AnimalKind *k = &k_kind[a->species];
  float hw = kind_hw(a->species);
  float hgt = kind_height(a->species);

  /* --- state machine --- */
  a->state_t -= dt;
  /* Whether this player counts as a threat at all. Crouching is how you walk up to
     a deer to look at it, so the default says a crouched player is not one; the
     Settings page has Always and Never for the people who want it either way.
     Nothing else about the animal changes - it still wanders and grazes, it just
     does not decide your presence is worth a sprint. */
  bool shy = (h->flee_policy == FLEE_ALWAYS) ||
             (h->flee_policy == FLEE_WHEN_RUNNING && !p->sneak);
  float dxp = p->pos.x - a->pos.x, dzp = p->pos.z - a->pos.z;
  float dp2 = dxp * dxp + dzp * dzp;
  bool close_now = shy && dp2 < A_FLEE_NEAR * A_FLEE_NEAR;
  bool still_spooked =
      shy && dp2 < A_FLEE_HYST * A_FLEE_HYST && a->state == ASTATE_FLEE;

  /* Birds leave the ground instead of running: a scare becomes a flight, and
     the whole air phase (climb, cruise, come down) happens in its own states. */
  if (is_bird(a->species) && (a->state == ASTATE_FLY || a->state == ASTATE_LAND)) {
    if (a->state == ASTATE_FLY)
      bird_fly(a, w, dt);
    else
      bird_land(a, w, dt);
    return;
  }
  if (is_bird(a->species) && close_now && a->on_ground) {
    a->state = ASTATE_FLY;
    a->state_t = bird_flight_time(a->species);
    a->fly_y = a->pos.y + bird_alt(a->species);
    a->heading = a->yaw; /* leave the way we are pointed */
    a->vy = 0.0f;
    return;
  }

  if (close_now || still_spooked) {
    if (a->state != ASTATE_FLEE) a->state_t = A_FLEE_TIME;
    a->state = ASTATE_FLEE;
    a->heading = atan2f(-dzp, -dxp); /* straight away from the player */
  } else if (a->state == ASTATE_FLEE && a->state_t <= 0.0f) {
    a->state = ASTATE_WALK;
    a->state_t = rng_range(&h->rng, 2.0f, 5.0f);
  } else if (a->state_t <= 0.0f) {
    switch (a->state) {
      case ASTATE_IDLE:
        /* chance of stopping for a bite before moving on */
        if (k->graze > 0.0f && rng_below(&h->rng, 4) == 0) {
          a->state = ASTATE_GRAZE;
          a->state_t = rng_range(&h->rng, 1.6f, 3.6f);
        } else {
          a->state = ASTATE_WALK;
          a->state_t = rng_range(&h->rng, 2.5f, 6.0f);
        }
        break;
      case ASTATE_GRAZE:
        a->state = ASTATE_WALK;
        a->state_t = rng_range(&h->rng, 2.5f, 6.0f);
        break;
      default: /* WALK */
        if (rng_below(&h->rng, 3) == 0) {
          a->state = ASTATE_IDLE;
          a->state_t = rng_range(&h->rng, 1.0f, 2.6f);
        } else {
          a->heading = rng_float(&h->rng) * 6.2831853f; /* new direction */
          a->state_t = rng_range(&h->rng, 3.0f, 7.0f);
        }
        break;
    }
  }

  bool moving = (a->state == ASTATE_WALK || a->state == ASTATE_FLEE);
  float want_speed = (a->state == ASTATE_FLEE) ? k->flee : k->walk;
  if (!moving) want_speed = 0.0f;

  /* --- steering --- */
  float target_yaw = a->heading;
  if (moving) {
    a->heading = steer_heading(w, a, a->heading);
    target_yaw = a->heading;
  } else if (a->state == ASTATE_GRAZE && k->graze > 0.0f) {
    /* nibbling: face the ground */
    float hp = -k->graze;
    a->head_pitch += (hp - a->head_pitch) * fox_clampf(4.0f * dt, 0.0f, 1.0f);
  }
  if (a->state != ASTATE_GRAZE)
    a->head_pitch += (0.0f - a->head_pitch) * fox_clampf(4.0f * dt, 0.0f, 1.0f);

  /* --- horizontal move with a per-axis block test (1-block walls stop them) --- */
  float fwd_x = -sinf(target_yaw), fwd_z = -cosf(target_yaw);
  a->prev_yaw = a->yaw;
  if (moving) a->yaw = turn_toward(a->yaw, target_yaw, 3.6f * dt);

  /* gentle acceleration so a spooked rabbit winds up rather than teleporting */
  float cur = a->speed;
  cur += (want_speed - cur) * fox_clampf(6.0f * dt, 0.0f, 1.0f);
  cur = fox_clampf(cur, 0.0f, k->flee);

  vec3 np = a->pos;
  np.x += fwd_x * cur * dt;
  if (kind_blocked(w, np, hw, hgt)) {
    /* try the step-up first: a one-block lip is a hop, not a wall */
    vec3 up = v3(np.x, a->pos.y + 1.0f, a->pos.z);
    if (a->on_ground && !kind_blocked(w, up, hw, hgt)) {
      np = up;
    } else {
      np.x = a->pos.x;
      cur *= 0.35f;
      a->heading = wrap_yaw(a->heading + 2.1f);
    }
  }
  np.z += fwd_z * cur * dt;
  if (kind_blocked(w, np, hw, hgt)) {
    vec3 up = v3(a->pos.x, a->pos.y + 1.0f, np.z);
    if (a->on_ground && !kind_blocked(w, up, hw, hgt)) {
      np = up;
    } else {
      np.z = a->pos.z;
      cur *= 0.35f;
      a->heading = wrap_yaw(a->heading - 2.1f);
    }
  }

  /* --- gravity, then snap to the top solid block under the feet --- */
  a->vy -= A_GRAVITY * dt;
  if (a->vy < -A_MAX_FALL) a->vy = -A_MAX_FALL;
  np.y += a->vy * dt;
  int bx = (int)floorf(np.x), bz = (int)floorf(np.z);
  int floor_y = stand_top_below(w, bx, bz, fox_clampi((int)floorf(np.y + hgt), 1, w->height - 1));
  float ground = (floor_y >= 0) ? (float)(floor_y + 1) : -8.0f;
  /* A bird that came down on a lake stays afloat: the surface holds it up. */
  bool afloat = is_bird(a->species) && np.y <= w->water_y + 1.05f &&
                water_depth(w, bx, (int)floorf(np.y) - 1, bz) > 0;
  if (afloat) {
    np.y = w->water_y + 1.02f;
    a->vy = 0.0f;
    a->on_ground = true;
  } else if (np.y <= ground) {
    np.y = ground; /* snapped onto the surface: no bounce, no jitter */
    a->vy = 0.0f;
    a->on_ground = true;
  } else {
    a->on_ground = false;
    if (kind_blocked(w, np, hw, hgt)) {
      /* the player dropped a block into the box: sit on top of it */
      vec3 lift = v3(np.x, (float)(floor_y + 1), np.z);
      np.y = kind_blocked(w, lift, hw, hgt) ? a->pos.y : lift.y;
      a->vy = 0.0f;
    }
  }

  /* stay inside the world box so nothing can walk out of the map */
  np.x = fox_clampf(np.x, hw + 0.05f, (float)w->spec->sx - hw - 0.05f);
  np.z = fox_clampf(np.z, hw + 0.05f, (float)w->spec->sz - hw - 0.05f);

  a->prev = a->pos;
  a->pos = np;
  a->speed = cur;
  /* The rig wants "how walk-like is this", so it is normalised against the
     walk speed and allowed to saturate: fleeing legs pump harder, they do not
     stretch past the pose. */
  a->speed01 = fox_clampf(cur / fox_maxf(0.2f, k->walk), 0.0f, 1.6f);
  a->phase += cur * dt * k->stride;
  if (a->phase > 1000.0f) a->phase -= 1000.0f;
}

/* ------------------------------------------------------------------ pool */

void herd_init(Herd *h, const World *w) {
  memset(h, 0, sizeof(*h));
  /* One seed per world: the same map always grows the same herds. */
  rng_seed(&h->rng, ((uint64_t)w->seed << 17) ^ 0x5a17c9e35b1u);
  /* Sensible starting point for a herd nobody has configured yet; the game loop
     overwrites both from the Settings page every frame. */
  h->limit = ANIMAL_LIMIT_DEFAULT;
  h->flee_policy = FLEE_WHEN_RUNNING;
}

static bool herd_chunk_loaded(const Herd *h, const World *w, const Animal *a) {
  (void)h;
  return world_chunk_ready(w, (int)a->pos.x / CHUNK_XZ, (int)a->pos.z / CHUNK_XZ);
}

void herd_update(Herd *h, const World *w, const Player *p, float dt) {
  /* Fixed step keeps the gravity term exact; game_frame runs at 60 Hz and a
   * straggling frame simply costs one extra pass. The leftover fraction lives
   * on the herd, not in a static, so a new world does not inherit the old
   * world's half-finished step. */
  float carry = h->step_carry + fox_clampf(dt, 0.0f, 0.25f);
  const float step = 1.0f / 60.0f;
  int guard = 0;
  for (;;) {
    for (int i = 0; i < ANIMAL_POOL; ++i) {
      Animal *a = &h->list[i];
      if (!a->active) continue;
      animal_update(h, w, p, a, step);
    }
    carry -= step;
    if (++guard >= 4 || carry < step) break;
  }
  h->step_carry = (guard >= 4) ? 0.0f : carry;

  /* --- spawn / despawn probes, rate limited: never a world scan --- */
  h->t_since_check += dt;
  int probes = 0;
  while (h->t_since_check >= A_CHECK_PERIOD && probes < 2) {
    h->t_since_check -= A_CHECK_PERIOD;
    probes++;

    /* count and retire first, so the top-up knows the real load */
    bool did_release = false;
    for (int i = 0; i < ANIMAL_POOL; ++i) {
      Animal *a = &h->list[i];
      if (!a->active) continue;
      float dx = a->pos.x - p->pos.x, dz = a->pos.z - p->pos.z;
      bool too_far = (dx * dx + dz * dz) > A_DESPAWN_D * A_DESPAWN_D;
      if (too_far || !herd_chunk_loaded(h, w, a) || a->pos.y < 0.0f) {
        a->active = false;
        h->despawns++;
        did_release = true;
        break; /* one release per probe keeps the work flat */
      }
    }

    int live = herd_live(h);
    /* The cap is the whole point of the Settings row: nothing spawns above it, and
     * lowering it mid-game releases the extras, farthest first, so the change is
     * visible on the next probe rather than after a walk. */
    int cap = fox_clampi(h->limit, ANIMAL_LIMIT_MIN, ANIMAL_POOL);
    if (live > cap) {
      int worst = -1;
      float worst_d2 = -1.0f;
      for (int i = 0; i < ANIMAL_POOL; ++i) {
        Animal *a = &h->list[i];
        if (!a->active) continue;
        float dx = a->pos.x - p->pos.x, dz = a->pos.z - p->pos.z;
        float d2 = dx * dx + dz * dz;
        if (d2 > worst_d2) {
          worst_d2 = d2;
          worst = i;
        }
      }
      if (worst >= 0) {
        h->list[worst].active = false;
        h->despawns++;
      }
      live--;
    }
    if (live < cap && (h->spawn_cool <= 0 || live < cap / 2)) {
      if (herd_try_spawn(h, w, p)) h->spawn_cool = did_release ? 1 : 2;
      else if (h->spawn_cool > 0) h->spawn_cool--;
    } else if (h->spawn_cool > 0) {
      h->spawn_cool--;
    }
  }
}

int herd_live(const Herd *h) {
  int n = 0;
  for (int i = 0; i < ANIMAL_POOL; ++i)
    if (h->list[i].active) n++;
  return n;
}

/* ------------------------------------------------------------------ submit */

int herd_submit(Herd *h, const World *w, Renderer *r, float alpha) {
  BoxInst tmp[RIG_MAX_BOXES];
  int boxes = 0;
  (void)w;
  for (int i = 0; i < ANIMAL_POOL; ++i) {
    Animal *a = &h->list[i];
    if (!a->active) continue;
    /* interpolate the previous sim step into this frame for smooth motion */
    vec3 pos = v3(fox_lerp(a->prev.x, a->pos.x, alpha), fox_lerp(a->prev.y, a->pos.y, alpha),
                  fox_lerp(a->prev.z, a->pos.z, alpha));
    float yaw = wrap_yaw(a->prev_yaw + wrap_yaw(a->yaw - a->prev_yaw) * alpha);
    int nb = rig_animal(tmp, RIG_MAX_BOXES, a->species, pos, yaw, a->phase, a->speed01,
                        a->head_pitch, a->scale);
    for (int b = 0; b < nb; ++b) {
      if (!renderer_box(r, &tmp[b])) return boxes; /* batch full: stop cleanly */
      boxes++;
    }
  }
  return boxes;
}
