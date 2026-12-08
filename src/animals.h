/* CuteCraft - the herds: the creatures that share a world with the player.
 *
 * A fixed pool of creatures lives around the player. They spawn on grass in a
 * ring ahead of the camera, wander with a small state machine, run from you as
 * much as the Settings page says they should, and are released once they drift
 * too far or their chunk goes away. All of it is driven from one seed so a world
 * always grows the same animals in the same places.
 */
#ifndef FOX_ANIMALS_H
#define FOX_ANIMALS_H

#include "cfg.h" /* FleePolicy and the herd size the Settings page offers */
#include "player.h"
#include "rigs.h"
#include "util.h"
#include "world.h"

typedef enum {
  ASTATE_IDLE = 0,
  ASTATE_WALK,
  ASTATE_GRAZE,
  ASTATE_FLEE,
  ASTATE_FLY,  /* birds only: airborne, climbing toward fly_y */
  ASTATE_LAND, /* birds only: coming down onto ground or water */
  ASTATE_COUNT
} AnimalState;

typedef struct {
  bool active;
  Species species;
  vec3 pos;   /* feet, world space */
  vec3 prev;  /* feet at the previous sim step, for interpolation */
  float yaw;  /* facing, radians */
  float prev_yaw;
  float vy;         /* vertical velocity, blocks/s */
  bool on_ground;
  float phase;
  float speed;   /* actual ground speed, blocks/s: flee is faster than walk */
  float speed01; /* 0..1 of this species' walk speed, for the leg animation  */
  float head_pitch;
  AnimalState state;
  float state_t;   /* seconds left in the current state */
  float heading;   /* where the wander wants to go, radians */
  float scale;     /* per-animal size wobble */
  float fly_y;     /* birds: altitude the current flight is climbing toward */
  uint32_t salt;   /* keeps each animal's dice rolls its own */
} Animal;

typedef struct {
  Animal list[ANIMAL_POOL];
  FoxRng rng;      /* one stream per world, advanced only on spawn/despawn */
  float t_since_check;
  float step_carry; /* unfinished fraction of a 1/60 sim step */
  int spawn_cool;  /* frames to wait before the next spawn attempt */
  uint32_t spawns, despawns; /* for the verbose log and the HUD */
  /* Both come straight out of the Settings page and are refreshed every frame, so
   * a change takes effect on the next step instead of on the next world. */
  int limit;                /* live creatures we try to keep, ANIMAL_POOL at most */
  FleePolicy flee_policy;
} Herd;

void herd_init(Herd *h, const World *w);
void herd_update(Herd *h, const World *w, const Player *p, float dt);
/* Writes every live animal into one box batch. Returns boxes written. */
int herd_submit(Herd *h, const World *w, Renderer *r, float alpha);
int herd_live(const Herd *h);

#endif /* FOX_ANIMALS_H */
