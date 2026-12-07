/* CuteCraft - the chips.
 *
 * Physics here is deliberately stupid: gravity, a bounce with no friction
 * model, and a stop when a solid voxel turns up under the chip. It reads as
 * debris because it is short-lived, not because it is accurate, and it stays
 * cheap enough to run on the same core that is meshing chunks.
 */
#include "particles.h"

#include <math.h>
#include <string.h>

#define P_GRAVITY 17.0f
#define P_BOUNCE 0.32f
#define P_DRAG 0.86f /* per second, applied horizontally while airborne */

/* Matches the face lighting the mesher bakes into terrain, so a chip leaving
 * a block does not change brightness on its way out. */
static const float k_face_shade[FACE_COUNT] = {0.78f, 0.78f, 1.00f, 0.50f, 0.88f, 0.88f};

static void face_dir(int face, vec3 *d) {
  switch (face) {
    case FACE_XP: *d = v3(1.0f, 0.0f, 0.0f); break;
    case FACE_XM: *d = v3(-1.0f, 0.0f, 0.0f); break;
    case FACE_YP: *d = v3(0.0f, 1.0f, 0.0f); break;
    case FACE_YM: *d = v3(0.0f, -1.0f, 0.0f); break;
    case FACE_ZP: *d = v3(0.0f, 0.0f, 1.0f); break;
    default: *d = v3(0.0f, 0.0f, -1.0f); break;
  }
}

void particles_init(Particles *ps, uint32_t seed) {
  memset(ps, 0, sizeof(*ps));
  rng_seed(&ps->rng, (uint64_t)seed * 0x9e3779b1u + 12345u);
}

void particles_clear(Particles *ps) {
  for (int i = 0; i < PARTICLE_MAX; ++i) ps->p[i].life = 0.0f;
  ps->live = 0;
}

/* The pool is a ring: a heavy burst overwrites the chips that are closest to
 * expiring anyway, which is what a player expects and never allocates. */
static Particle *alloc(Particles *ps) {
  Particle *best = &ps->p[ps->next];
  float least = best->life;
  for (int k = 0; k < PARTICLE_MAX; ++k) {
    int i = ps->next + k;
    if (i >= PARTICLE_MAX) i -= PARTICLE_MAX;
    const Particle *c = &ps->p[i];
    if (c->life <= 0.0f) {
      best = (Particle *)c;
      least = 0.0f;
      ps->next = (i + 1) % PARTICLE_MAX;
      return best;
    }
    if (c->life < least) {
      least = c->life;
      best = (Particle *)c;
    }
  }
  ps->next = (int)((ps->next + 1) % PARTICLE_MAX);
  return best;
}

static Particle *spawn(Particles *ps, vec3 pos, vec3 vel, float life, float size, uint8_t tile,
                       float shade) {
  Particle *p = alloc(ps);
  memset(p, 0, sizeof(*p));
  p->pos = pos;
  p->vel = vel;
  p->life = life;
  p->inv_life = 1.0f / fox_maxf(0.05f, life);
  p->size = size;
  p->yaw = rng_float(&ps->rng) * 6.2831853f;
  p->spin = rng_range(&ps->rng, -5.0f, 5.0f);
  p->tile = tile;
  p->shade = (uint8_t)(fox_clampf(shade, 0.0f, 1.0f) * 255.0f);
  return p;
}

int particles_break(Particles *ps, vec3 voxel, int face, Block b, int n) {
  if (n > PARTICLE_MAX) n = PARTICLE_MAX;
  vec3 nd;
  face_dir(face, &nd);
  /* Grass chips should be green, so take the tile of the face that was hit and
     fall back to the block's top face when that one is unset. */
  uint8_t tile = k_blocks[b].tile[face];
  if (!tile) tile = k_blocks[b].tile[FACE_YP];
  float shade = k_face_shade[face];

  int made = 0;
  for (int i = 0; i < n; ++i) {
    vec3 at = v3(voxel.x + 0.5f + nd.x * 0.48f + rng_range(&ps->rng, -0.36f, 0.36f),
                 voxel.y + 0.5f + nd.y * 0.48f + rng_range(&ps->rng, -0.36f, 0.36f),
                 voxel.z + 0.5f + nd.z * 0.48f + rng_range(&ps->rng, -0.36f, 0.36f));
    float lift = rng_range(&ps->rng, 0.9f, 2.3f);
    vec3 vel = v3(nd.x * 1.6f + rng_range(&ps->rng, -1.0f, 1.0f), nd.y * 1.6f + lift,
                  nd.z * 1.6f + rng_range(&ps->rng, -1.0f, 1.0f));
    spawn(ps, at, vel, rng_range(&ps->rng, 0.45f, 0.95f), rng_range(&ps->rng, 0.045f, 0.085f), tile,
          shade);
    made++;
  }
  return made;
}

int particles_dust(Particles *ps, vec3 feet, Block under, int n) {
  if (n > 6) n = 6; /* footsteps must never crowd out a break burst */
  uint8_t tile = k_blocks[under].tile[FACE_YP];
  if (!tile) tile = k_blocks[BLK_DIRT].tile[FACE_YP];
  for (int i = 0; i < n; ++i) {
    vec3 at = v3(feet.x + rng_range(&ps->rng, -0.22f, 0.22f), feet.y + 0.03f,
                 feet.z + rng_range(&ps->rng, -0.22f, 0.22f));
    vec3 vel = v3(rng_range(&ps->rng, -0.5f, 0.5f), rng_range(&ps->rng, 0.25f, 0.75f),
                  rng_range(&ps->rng, -0.5f, 0.5f));
    spawn(ps, at, vel, rng_range(&ps->rng, 0.22f, 0.42f), rng_range(&ps->rng, 0.03f, 0.05f), tile,
          0.86f);
  }
  return n;
}

void particles_update(Particles *ps, const World *w, float dt) {
  for (int i = 0; i < PARTICLE_MAX; ++i) {
    Particle *p = &ps->p[i];
    if (p->life <= 0.0f) continue;
    p->life -= dt;
    if (p->life <= 0.0f) {
      p->life = 0.0f;
      continue;
    }
    if (p->grounded) {
      /* Sliding to a halt on top of the block rather than jittering. */
      p->vel.x *= P_DRAG;
      p->vel.z *= P_DRAG;
      p->spin *= P_DRAG;
    } else {
      p->vel.y -= P_GRAVITY * dt;
      float drag = 1.0f - (1.0f - P_DRAG) * dt * 60.0f;
      p->vel.x *= fox_clampf(drag, 0.5f, 1.0f);
      p->vel.z *= fox_clampf(drag, 0.5f, 1.0f);
    }
    p->yaw += p->spin * dt;

    vec3 np = v3(p->pos.x + p->vel.x * dt, p->pos.y + p->vel.y * dt, p->pos.z + p->vel.z * dt);

    /* Only the downward case matters: chips are small enough that a side hit
       is indistinguishable from them having stopped. */
    if (p->vel.y <= 0.0f) {
      float foot = np.y - p->size;
      if (world_solid_at(w, (int)floorf(np.x), (int)floorf(foot), (int)floorf(np.z))) {
        np.y = (float)floorf(foot) + 1.0f + p->size;
        if (p->vel.y < -0.6f) {
          p->vel.y = -p->vel.y * P_BOUNCE;
          p->vel.x *= 0.6f;
          p->vel.z *= 0.6f;
        } else {
          p->vel.y = 0.0f;
          p->grounded = 1;
        }
      }
    }
    p->pos = np;
  }
}

int particles_submit(Particles *ps, Renderer *r) {
  int n = 0;
  for (int i = 0; i < PARTICLE_MAX; ++i) {
    const Particle *p = &ps->p[i];
    if (p->life <= 0.0f) continue;
    /* Fade over the last third of the life instead of the whole thing: chips
       stay solid while they read as debris, then go. */
    float t = p->life * p->inv_life;
    float a = fox_clampf(t * 3.0f, 0.0f, 1.0f);
    BoxInst b;
    memset(&b, 0, sizeof(b));
    b.x = p->pos.x;
    b.y = p->pos.y;
    b.z = p->pos.z;
    b.hx = b.hy = b.hz = p->size * (0.55f + 0.45f * t);
    b.yaw = p->yaw;
    b.tile = p->tile;
    float s = (float)p->shade / 255.0f;
    b.r = b.g = b.b = s;
    b.a = a;
    if (!renderer_box(r, &b)) break; /* batch full: the herd wins */
    n++;
  }
  ps->live = n;
  return n;
}
