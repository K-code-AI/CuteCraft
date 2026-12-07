/* CuteCraft - block chips and footstep dust.
 *
 * A particle is one of the boxes the creatures are already built from, so the
 * effect costs no extra draw call. The herd needs at most 10 animals x 40
 * boxes of the 512-box batch, which leaves this pool room to share the submit.
 */
#ifndef FOX_PARTICLES_H
#define FOX_PARTICLES_H

#include "mat.h"
#include "renderer.h"
#include "util.h"
#include "world.h"

#define PARTICLE_MAX 96 /* 96 + 400 creature boxes still fits the 512 batch */

typedef struct {
  vec3 pos, vel;
  float life;     /* seconds left                                        */
  float inv_life; /* 1 / lifetime, so the fade needs no divide per frame  */
  float size;     /* half extent, blocks                                  */
  float yaw, spin;
  uint8_t tile;
  uint8_t shade;  /* 0..255, face lighting baked once at spawn */
  uint8_t grounded;
} Particle;

typedef struct {
  Particle p[PARTICLE_MAX];
  int next; /* ring cursor: the oldest chip is recycled when the pool is full */
  int live; /* boxes handed to the batch last frame, for the debug readout    */
  FoxRng rng;
} Particles;

void particles_init(Particles *ps, uint32_t seed);
void particles_clear(Particles *ps);

/* Chips flying off a broken voxel. `face` is the face the player hit: it sets
 * the tile the chips are cut from, the initial shove and the lighting. */
int particles_break(Particles *ps, vec3 voxel, int face, Block b, int n);

/* A small, quiet puff where feet meet the ground. */
int particles_dust(Particles *ps, vec3 feet, Block under, int n);

/* Gravity, one bounce, world collision and expiry. */
void particles_update(Particles *ps, const World *w, float dt);

/* Adds the live chips to the renderer's box batch. Returns the number of
 * boxes actually taken, which is what the debug readout wants. */
int particles_submit(Particles *ps, Renderer *r);

#endif /* FOX_PARTICLES_H */
