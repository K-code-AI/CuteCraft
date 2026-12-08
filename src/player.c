#include "player.h"
#include "util.h"

#include <math.h>

#define WALK_SPEED 4.2f
#define SNEAK_SPEED 1.7f
#define FLY_SPEED 9.0f
#define GRAVITY 24.0f
#define JUMP_VEL 7.8f
#define MAX_FALL 42.0f
#define BODY_TURN 8.0f /* rad/s the model spends catching up with the crosshair */
#define STEP_LIFT_SPEED 3.0f /* blocks/s: the rate a half-block step lifts the feet */
#define STAND_SPEED 0.08f /* blocks/s: below this the fox is standing, not walking */

static bool box_blocked(const World *w, vec3 p) {
  int x0 = (int)floorf(p.x - P_HALF_W + 0.001f), x1 = (int)floorf(p.x + P_HALF_W - 0.001f);
  int z0 = (int)floorf(p.z - P_HALF_W + 0.001f), z1 = (int)floorf(p.z + P_HALF_W - 0.001f);
  int y0 = (int)floorf(p.y + 0.001f), y1 = (int)floorf(p.y + P_HEIGHT - 0.001f);
  for (int y = y0; y <= y1; ++y)
    for (int z = z0; z <= z1; ++z)
      for (int x = x0; x <= x1; ++x) {
        const BlockInfo *bi = &k_blocks[world_get(w, x, y, z)];
        if (!bi->solid) continue;
        /* a slab only fills the bottom half of its cell: feet above the
         * top surface walk straight over it */
        if (bi->shape == SHAPE_SLAB && p.y >= (float)y + 0.5f) continue;
        if (bi->shape == SHAPE_STAIR) {
          /* bottom half is a full cell; the raised half is one side of it */
          if (p.y >= (float)y + 0.5f) {
            int rise = world_stair_rise(w, x, y, z, world_get(w, x, y, z));
            float rx0 = rise == FACE_XM ? (float)x : (float)x + 0.5f;
            float rx1 = rise == FACE_XP ? (float)x + 1.0f : (float)x + 0.5f;
            float rz0 = rise == FACE_ZM ? (float)z : (float)z + 0.5f;
            float rz1 = rise == FACE_ZP ? (float)z + 1.0f : (float)z + 0.5f;
            if (p.x + P_HALF_W <= rx0 || p.x - P_HALF_W >= rx1 || p.z + P_HALF_W <= rz0 ||
                p.z - P_HALF_W >= rz1)
              continue;
          }
          return true;
        }
        return true;
      }
  return false;
}

/* The starter kit: the natural blocks a build starts from plus the two colours
 * every first house needs. The inventory carries the rest of the library. */
const int k_hotbar_default[HOTBAR_SLOTS] = {
    BLK_GRASS, BLK_DIRT, BLK_PLANK, BLK_LOG,   BLK_LEAVES,
    BLK_STONE, BLK_COBBLE, BLK_SAND, BLK_RED,  BLK_BLUE};

void player_init(Player *p, const World *w) {
  float sp[3];
  world_find_spawn(w, sp);
  p->pos = v3(sp[0], sp[1], sp[2]);
  p->vel = v3(0, 0, 0);
  p->yaw = 0.6f;
  p->pitch = P_PITCH0;
  p->body_yaw = p->yaw;
  p->on_ground = false;
  p->flying = false;
  p->third_person = false;
  p->sneak = false;
  p->sneak_locked = false;
  p->walk_phase = 0.0f;
  p->speed01 = 0.0f;
  p->lift_to = -1.0f;
  p->sel = 0;
  p->has_target = false;
  p->target = BLK_AIR;
  p->act_cooldown = 0.0f;
  p->jump_edge_time = -10.0f;
  for (int i = 0; i < HOTBAR_SLOTS; ++i) p->hotbar[i] = k_hotbar_default[i];
}

vec3 player_eye(const Player *p) { return v3(p->pos.x, p->pos.y + P_EYE, p->pos.z); }

vec3 player_look(const Player *p) { return m4_dir(p->yaw, p->pitch); }

/* The ray the cursor actually travels along. In first person that is the eye; in
 * third person the camera sits behind the fox, and a ray started at the eye would
 * mark a block off to the side of the crosshair you are aiming with. */
void player_update_target_view(Player *p, const World *w, vec3 origin, vec3 dir, float reach) {
  vec3 hit, n;
  int bx, by, bz, nx, ny, nz;
  Block b = world_raycast_target(w, origin, dir, reach, &hit, &n, &bx, &by, &bz, &nx, &ny, &nz,
                                 false);
  p->has_target = (b != BLK_AIR);
  p->target = b;
  /* On a miss the ray writes nothing, so clear the fields rather than leaving
   * whatever was on the stack: the aim line in the log read as a real voxel. */
  p->tx = p->has_target ? bx : 0;
  p->ty = p->has_target ? by : 0;
  p->tz = p->has_target ? bz : 0;
  p->nx = p->has_target ? nx : 0;
  p->ny = p->has_target ? ny : 0;
  p->nz = p->has_target ? nz : 0;
}

void player_update_target(Player *p, const World *w) {
  player_update_target_view(p, w, player_eye(p), player_look(p), P_REACH);
}

/* How far the ground ahead rises, in blocks, or 0 when it does not. *walk comes
 * back set when the rise is a half-block step - a slab top, a stair's open half,
 * the ledge behind a stair's rise - which the feet climb smoothly at
 * STEP_LIFT_SPEED in every case, setting or not setting `auto_jump`. A full-block
 * step clears *walk: it obeys `auto_jump`, hopping when on and staying a wall
 * when off. The old code snapped the feet up a flat 1.02 for any obstruction,
 * which read as a teleport and overshot half-block tops by half a block. */
static float step_height(const Player *p, const World *w, float nx, float nz, bool *walk) {
  if (!p->on_ground || p->flying || p->lift_to > p->pos.y) return 0.0f;
  *walk = false;
  if (!box_blocked(w, v3(nx, p->pos.y + 0.5f, nz))) {
    /* an open band this low can only mean a slab or a stair bottom below it,
     * so the lift always has something to stand on */
    *walk = true;
    return 0.5f;
  }
  if (box_blocked(w, v3(nx, p->pos.y + 1.0f, nz))) return 0.0f;
  /* The top is one block up: a stair makes it a rise you walk, a full cube is
   * the step `auto_jump` governs. */
  int cy = (int)floorf(p->pos.y + 0.999f);
  int x0 = (int)floorf(nx - P_HALF_W + 0.001f), x1 = (int)floorf(nx + P_HALF_W - 0.001f);
  int z0 = (int)floorf(nz - P_HALF_W + 0.001f), z1 = (int)floorf(nz + P_HALF_W - 0.001f);
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x) {
      const BlockInfo *bi = &k_blocks[world_get(w, x, cy, z)];
      if (bi->solid && bi->shape == SHAPE_STAIR) {
        *walk = true;
        return 1.0f;
      }
    }
  if (!cfg.auto_jump) return 0.0f;
  return 1.0f;
}

void player_update(Player *p, const World *w, const Intent *in, float dt) {
  /* --- look --- */
  p->yaw -= in->look_x;
  p->pitch += in->look_y;
  if (p->pitch > 1.5f) p->pitch = 1.5f;
  if (p->pitch < -1.5f) p->pitch = -1.5f;
  while (p->yaw > 3.14159265f) p->yaw -= 6.2831853f;
  while (p->yaw < -3.14159265f) p->yaw += 6.2831853f;

  /* --- toggles --- */
  if (in->press[ACT_VIEW]) p->third_person = !p->third_person;
  if (in->press[ACT_FLY]) p->flying = !p->flying;

  /* Crouching is a mode you switch into, not a button you have to keep pinned. On the
     handheld the thumb that holds B is the thumb that steers, so an earlier design where
     sneaking meant holding the key cost you the ability to walk while small. One press
     settles down, the next stands up. In flight the same button still means down, and is
     read held there, because flying already frees the other thumb for the stick.
     `sneak_hold` in the config puts the hold form back for players who prefer it. */
  if (cfg.sneak_hold) {
    p->sneak = in->act[ACT_SNEAK] && !p->flying;
    p->sneak_locked = p->sneak;
  } else {
    if (in->press[ACT_SNEAK] && !p->flying) p->sneak_locked = !p->sneak_locked;
    p->sneak = p->sneak_locked && !p->flying;
  }

  /* --- horizontal wish direction --- */
  float fx = -sinf(p->yaw), fz = -cosf(p->yaw);
  float rx = cosf(p->yaw), rz = -sinf(p->yaw);
  float wx = rx * in->move_x + fx * in->move_z;
  float wz = rz * in->move_x + fz * in->move_z;
  float wl = sqrtf(wx * wx + wz * wz);
  if (wl > 1.0f) {
    wx /= wl;
    wz /= wl;
    wl = 1.0f;
  }
  float speed = p->flying ? FLY_SPEED : (p->sneak ? SNEAK_SPEED : WALK_SPEED);
  float target_vx = wx * speed, target_vz = wz * speed;

  /* quick acceleration keeps the fox responsive without feeling slippery */
  float accel = p->on_ground || p->flying ? 18.0f : 6.0f;
  p->vel.x += (target_vx - p->vel.x) * fox_clampf(accel * dt, 0.0f, 1.0f);
  p->vel.z += (target_vz - p->vel.z) * fox_clampf(accel * dt, 0.0f, 1.0f);

  /* --- vertical --- */
  if (p->flying) {
    p->lift_to = -1.0f; /* flight abandons any step lift in progress */
    float vy = 0.0f;
    if (in->act[ACT_JUMP]) vy += FLY_SPEED * 0.75f;
    if (in->act[ACT_SNEAK]) vy -= FLY_SPEED * 0.75f;
    p->vel.y += (vy - p->vel.y) * fox_clampf(18.0f * dt, 0.0f, 1.0f);
  } else if (in->press[ACT_JUMP] && p->on_ground) {
    p->vel.y = JUMP_VEL;
    p->on_ground = false;
    /* Jumping stands you up: the crouch lock used to survive a jump, so
     * the fox sailed off still crouched. */
    p->sneak_locked = false;
    p->lift_to = -1.0f; /* and a jump abandons any lift still in flight */
  } else if (p->lift_to > p->pos.y) {
    /* A half-block step climbs at a fixed rate instead of snapping: the feet
     * rise while the horizontal collision below keeps doing its job. */
    float d = p->lift_to - p->pos.y, rise = STEP_LIFT_SPEED * dt;
    p->pos.y += d <= rise ? d : rise;
    if (p->pos.y >= p->lift_to - 0.0001f) {
      p->pos.y = p->lift_to;
      p->lift_to = -1.0f;
    }
    p->vel.y = 0.0f;
  } else {
    p->vel.y -= GRAVITY * dt;
    if (p->vel.y < -MAX_FALL) p->vel.y = -MAX_FALL;
  }

  /* --- integrate with per-axis voxel collision --- */
  vec3 np = p->pos;
  np.x += p->vel.x * dt;
  if (box_blocked(w, np)) {
    bool walk;
    float h = step_height(p, w, np.x, p->pos.z, &walk);
    if (h > 0.0f) {
      if (walk)
        p->lift_to = p->pos.y + h; /* climb it smoothly from the next frame on */
      else {
        p->vel.y = JUMP_VEL; /* the auto-jump hop: a real arc, not a teleport */
        p->on_ground = false;
      }
      np = p->pos;
    } else if (p->vel.y <= 0.0f) {
      np.x = p->pos.x;
      p->vel.x = 0.0f;
    } else {
      np.x = p->pos.x; /* rising over the step: keep the push for the hop */
    }
  }
  np.z += p->vel.z * dt;
  if (box_blocked(w, np)) {
    bool walk;
    float h = step_height(p, w, p->pos.x, np.z, &walk);
    if (h > 0.0f) {
      if (walk)
        p->lift_to = p->pos.y + h;
      else {
        p->vel.y = JUMP_VEL;
        p->on_ground = false;
      }
      np = p->pos;
    } else if (p->vel.y <= 0.0f) {
      np.z = p->pos.z;
      p->vel.z = 0.0f;
    } else {
      np.z = p->pos.z; /* rising over the step: keep the push for the hop */
    }
  }
  np.y += p->vel.y * dt;
  if (box_blocked(w, np)) {
    if (p->vel.y < 0.0f) {
      p->on_ground = true;
      np.y = (float)(int)(p->pos.y + 0.0001f);
      while (box_blocked(w, np)) np.y += 0.001f;
    }
    p->vel.y = 0.0f;
  } else if (p->vel.y < -0.01f) {
    p->on_ground = false;
  }
  p->pos = np;

  /* stay inside the world box */
  float lo = P_HALF_W + 0.02f;
  float hi_x = (float)w->spec->sx - P_HALF_W - 0.02f;
  float hi_z = (float)w->spec->sz - P_HALF_W - 0.02f;
  p->pos.x = fox_clampf(p->pos.x, lo, hi_x);
  p->pos.z = fox_clampf(p->pos.z, lo, hi_z);
  if (p->pos.y < -4.0f) {
    float sp2[3];
    world_find_spawn(w, sp2);
    p->pos = v3(sp2[0], sp2[1] + 1.0f, sp2[2]);
    p->vel = v3(0, 0, 0);
  }
  if (p->pos.y + P_HEIGHT > (float)w->height) p->pos.y = (float)w->height - P_HEIGHT - 0.01f;

  /* ground probe, so standing still still reads as grounded */
  vec3 probe = p->pos;
  probe.y -= 0.04f;
  if (p->vel.y <= 0.0f && box_blocked(w, probe)) p->on_ground = true;

  /* --- animation --- */
  float hs = sqrtf(p->vel.x * p->vel.x + p->vel.z * p->vel.z);
  p->speed01 = fox_clampf(hs / WALK_SPEED, 0.0f, 1.4f);
  p->walk_phase += hs * dt * 2.4f;
  if (p->walk_phase > 1000.0f) p->walk_phase -= 1000.0f;

  /* Which way the model points. In first person nobody can see it, so it keeps
     tracking the camera exactly as it always did. In third person the fox is the
     thing on screen: swinging the camera around to look behind used to spin it on
     its heels while its feet stayed put. Now it only turns to face the crosshair
     while its feet are actually moving, and holds its heading when standing still
     - which also means you can orbit the camera and study the model. */
  if (!p->third_person) {
    p->body_yaw = p->yaw;
  } else if (hs > STAND_SPEED) {
    float d = p->yaw - p->body_yaw;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    float step = BODY_TURN * dt;
    p->body_yaw += fox_clampf(d, -step, step);
  }
  while (p->body_yaw > 3.14159265f) p->body_yaw -= 6.2831853f;
  while (p->body_yaw < -3.14159265f) p->body_yaw += 6.2831853f;

  if (p->act_cooldown > 0.0f) p->act_cooldown -= dt;
  /* Aiming is deliberately not decided here. It belongs to the frame, after the
     camera has settled: in third person the camera is not where the eye is, and
     having the body pick as well meant two rays fighting over one outline. */
}
