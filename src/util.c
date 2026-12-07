#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static bool g_verbose = false;

void fox_log_set_verbose(bool on) { g_verbose = on; }
bool fox_log_verbose(void) { return g_verbose; }

double fox_now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void fox_log(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  va_end(ap);
}

uint32_t fox_hash_u32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}

uint32_t fox_hash3(int x, int y, int z, uint32_t seed) {
  uint32_t h = seed;
  h ^= (uint32_t)x * 0x9e3779b1U;
  h = fox_hash_u32(h);
  h ^= (uint32_t)y * 0x85ebca77U;
  h = fox_hash_u32(h);
  h ^= (uint32_t)z * 0xc2b2ae3dU;
  return fox_hash_u32(h);
}

float fox_hashf(int x, int y, int z, uint32_t seed) {
  return (float)(fox_hash3(x, y, z, seed) >> 8) * (1.0f / 16777216.0f);
}

void rng_seed(FoxRng *r, uint64_t seed) { r->s = seed ? seed : 0x9e3779b97f4a7c15ULL; }

uint32_t rng_next(FoxRng *r) {
  /* xorshift64*, cheap and good enough for gameplay decisions */
  uint64_t x = r->s;
  x ^= x >> 12;
  x ^= x << 25;
  x ^= x >> 27;
  r->s = x;
  return (uint32_t)((x * 0x2545F4914F6CDD1DULL) >> 32);
}

float rng_float(FoxRng *r) { return (float)(rng_next(r) >> 8) * (1.0f / 16777216.0f); }

float rng_range(FoxRng *r, float lo, float hi) { return lo + (hi - lo) * rng_float(r); }

int rng_below(FoxRng *r, int n) { return n > 0 ? (int)(rng_float(r) * (float)n) : 0; }

void *fox_read_file(const char *path, size_t *out_len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
  long len = ftell(f);
  if (len < 0) { fclose(f); return NULL; }
  rewind(f);
  void *buf = malloc((size_t)len + 1);
  if (!buf) { fclose(f); return NULL; }
  size_t got = fread(buf, 1, (size_t)len, f);
  fclose(f);
  ((char *)buf)[got] = '\0';
  if (out_len) *out_len = got;
  return buf;
}

bool fox_write_file_atomic(const char *path, const void *data, size_t len) {
  char tmp[1024];
  if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return false;
  FILE *f = fopen(tmp, "wb");
  if (!f) return false;
  size_t wrote = fwrite(data, 1, len, f);
  fflush(f);
  fsync(fileno(f));
  fclose(f);
  if (wrote != len) { remove(tmp); return false; }
  if (rename(tmp, path) != 0) { remove(tmp); return false; }
  return true;
}
