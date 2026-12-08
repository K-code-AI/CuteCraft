/* CuteCraft - box rigs for the fox player and the roaming animals.
 *
 * Every creature is a handful of textured boxes so there are no model files,
 * and all of them land in one batched draw call.
 */
#ifndef FOX_RIGS_H
#define FOX_RIGS_H

#include "renderer.h"

typedef enum {
  SPECIES_RABBIT = 0,
  SPECIES_CHICKEN,
  SPECIES_DEER,
  SPECIES_FOX,
  SPECIES_BOAR,
  SPECIES_WOLF,
  SPECIES_DUCK,
  SPECIES_EAGLE,
  SPECIES_FISH,
  SPECIES_TURTLE,
  SPECIES_PANDA,
  SPECIES_AXOLOTL,
  SPECIES_TIGER,
  SPECIES_WHITE_TIGER,
  SPECIES_COUNT
} Species;

/* Writes the boxes for one creature into out (world space, feet at pos.y) and
 * returns how many were written. */
int rig_animal(BoxInst *out, int max, Species s, vec3 pos, float yaw, float walk_phase,
               float speed01, float head_pitch, float scale);

#define RIG_MAX_BOXES 40 /* the deer is the busiest rig */

const char *species_name(Species s);

/* False for the species that only make sense as wildlife (fish, eagle): the
 * player form picker skips them. */
bool species_playable(Species s);

#endif /* FOX_RIGS_H */
