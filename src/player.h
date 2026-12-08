/* CuteCraft - the fox player: movement, collision and animation state. */
#ifndef FOX_PLAYER_H
#define FOX_PLAYER_H

#include "input.h"
#include "world.h"

#define HOTBAR_SLOTS 10 /* a compact bar; the whole library lives in the inventory */

/* The starter palette, shared by a new player and by a save that predates a
 * slot being added. */
extern const int k_hotbar_default[HOTBAR_SLOTS];
#define P_HALF_W 0.31f
#define P_HEIGHT 1.30f
#define P_EYE 1.18f
#define P_PITCH0 -0.12f /* the neutral look; the third-person orbit anchors here */
#define P_REACH 6.0f

typedef struct {
  vec3 pos; /* feet */
  vec3 vel;
  float yaw, pitch;
  float body_yaw; /* which way the model points. It trails `yaw` in third person so
                   * swinging the camera around does not spin the fox on its heels. */
  bool on_ground;
  bool flying;
  bool third_person;
  bool sneak;
  bool sneak_locked; /* the pressed-and-released half of `sneak`: crouching is a mode */
  float walk_phase;
  float speed01; /* 0..1 of walking speed, drives the leg animation */
  float lift_to; /* feet target while a half-block step lifts us; -1 when idle */

  int hotbar[HOTBAR_SLOTS];
  int sel;

  bool has_target;
  int tx, ty, tz; /* targeted voxel */
  int nx, ny, nz; /* face normal, where a new block would go */
  Block target;
  float act_cooldown;
  float jump_edge_time; /* for double-tap fly toggle */
} Player;

void player_init(Player *p, const World *w);
void player_update(Player *p, const World *w, const Intent *in, float dt);
vec3 player_eye(const Player *p);
vec3 player_look(const Player *p);
void player_update_target(Player *p, const World *w);
/* Same, from an arbitrary camera ray; third person needs it so the highlighted voxel
 * is the one under the crosshair. `reach` is the ray length in blocks. */
void player_update_target_view(Player *p, const World *w, vec3 origin, vec3 dir, float reach);

#endif /* FOX_PLAYER_H */
