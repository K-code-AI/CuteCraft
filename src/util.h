/* CuteCraft - small shared helpers. No dependencies beyond libc. */
#ifndef FOX_UTIL_H
#define FOX_UTIL_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FOX_ARRAY(a) ((int)(sizeof(a) / sizeof((a)[0])))

static inline float fox_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int fox_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float fox_lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline float fox_smooth(float t) { return t * t * (3.0f - 2.0f * t); }
static inline float fox_minf(float a, float b) { return a < b ? a : b; }
static inline float fox_maxf(float a, float b) { return a > b ? a : b; }
static inline int fox_min(int a, int b) { return a < b ? a : b; }
static inline int fox_maxi(int a, int b) { return a > b ? a : b; }
static inline float fox_smooth_between(float e0, float e1, float x) {
  return fox_smooth(fox_clampf((x - e0) / (e1 - e0), 0.0f, 1.0f));
}

/* Deterministic hash helpers - the whole game is procedural, so every random
 * look must be reproducible from one seed. */
uint32_t fox_hash_u32(uint32_t x);
uint32_t fox_hash3(int x, int y, int z, uint32_t seed);
float fox_hashf(int x, int y, int z, uint32_t seed); /* [0,1) */

typedef struct { uint64_t s; } FoxRng;
void rng_seed(FoxRng *r, uint64_t seed);
uint32_t rng_next(FoxRng *r);
float rng_float(FoxRng *r);            /* [0,1) */
float rng_range(FoxRng *r, float lo, float hi);
int rng_below(FoxRng *r, int n);       /* [0,n) */

/* File helpers used by the save system and the config loader. */
void *fox_read_file(const char *path, size_t *out_len);           /* free() the result */
bool fox_write_file_atomic(const char *path, const void *data, size_t len);

void fox_log_set_verbose(bool on);
bool fox_log_verbose(void);
void fox_log(const char *fmt, ...);

double fox_now(void); /* monotonic seconds, for profiling */

#endif /* FOX_UTIL_H */
