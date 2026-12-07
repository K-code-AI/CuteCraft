/* CuteCraft - seeded value noise used by worldgen and the procedural textures. */
#ifndef FOX_NOISE_H
#define FOX_NOISE_H

#include <stdint.h>

/* Smooth value noise, output [0,1]. Coordinates are in noise units. */
float noise2(float x, float y, uint32_t seed);
float noise3(float x, float y, float z, uint32_t seed);

/* Fractal brownian motion, output roughly [0,1]. */
float fbm2(float x, float y, int octaves, uint32_t seed);

/* Ridged variant, good for mountain ridges and bark grain. */
float ridge2(float x, float y, int octaves, uint32_t seed);

#endif /* FOX_NOISE_H */
