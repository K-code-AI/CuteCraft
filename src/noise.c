#include "noise.h"
#include "util.h"

static float lat2(int x, int y, uint32_t seed) { return fox_hashf(x, y, 0, seed); }

static float lat3(int x, int y, int z, uint32_t seed) { return fox_hashf(x, y, z, seed); }

float noise2(float x, float y, uint32_t seed) {
  int x0 = (int)__builtin_floorf(x), y0 = (int)__builtin_floorf(y);
  float fx = fox_smooth(x - (float)x0), fy = fox_smooth(y - (float)y0);
  float a = lat2(x0, y0, seed);
  float b = lat2(x0 + 1, y0, seed);
  float c = lat2(x0, y0 + 1, seed);
  float d = lat2(x0 + 1, y0 + 1, seed);
  return fox_lerp(fox_lerp(a, b, fx), fox_lerp(c, d, fx), fy);
}

float noise3(float x, float y, float z, uint32_t seed) {
  int x0 = (int)__builtin_floorf(x), y0 = (int)__builtin_floorf(y), z0 = (int)__builtin_floorf(z);
  float fx = fox_smooth(x - (float)x0), fy = fox_smooth(y - (float)y0), fz = fox_smooth(z - (float)z0);
  float c000 = lat3(x0, y0, z0, seed), c100 = lat3(x0 + 1, y0, z0, seed);
  float c010 = lat3(x0, y0 + 1, z0, seed), c110 = lat3(x0 + 1, y0 + 1, z0, seed);
  float c001 = lat3(x0, y0, z0 + 1, seed), c101 = lat3(x0 + 1, y0, z0 + 1, seed);
  float c011 = lat3(x0, y0 + 1, z0 + 1, seed), c111 = lat3(x0 + 1, y0 + 1, z0 + 1, seed);
  float x00 = fox_lerp(c000, c100, fx), x10 = fox_lerp(c010, c110, fx);
  float x01 = fox_lerp(c001, c101, fx), x11 = fox_lerp(c011, c111, fx);
  return fox_lerp(fox_lerp(x00, x10, fy), fox_lerp(x01, x11, fy), fz);
}

float fbm2(float x, float y, int octaves, uint32_t seed) {
  float sum = 0.0f, amp = 0.5f, norm = 0.0f, fx = x, fy = y;
  for (int i = 0; i < octaves; ++i) {
    sum += amp * noise2(fx, fy, seed + (uint32_t)i * 7919u);
    norm += amp;
    fx *= 2.03f;
    fy *= 1.97f;
    amp *= 0.5f;
  }
  return norm > 0.0f ? sum / norm : 0.0f;
}

float ridge2(float x, float y, int octaves, uint32_t seed) {
  float sum = 0.0f, amp = 0.5f, norm = 0.0f, fx = x, fy = y;
  for (int i = 0; i < octaves; ++i) {
    float n = noise2(fx, fy, seed + (uint32_t)i * 104729u);
    float r = 1.0f - (n < 0.0f ? 0.0f : (n > 1.0f ? 1.0f : n));
    sum += amp * r * r;
    norm += amp;
    fx *= 2.11f;
    fy *= 1.89f;
    amp *= 0.5f;
  }
  return norm > 0.0f ? sum / norm : 0.0f;
}
