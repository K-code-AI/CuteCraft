/* CuteCraft - vec3 / mat4 / frustum. Column-major matrices, GLSL compatible. */
#ifndef FOX_MAT_H
#define FOX_MAT_H

#include <math.h>
#include <stdbool.h>

typedef struct { float x, y, z; } vec3;

static inline vec3 v3(float x, float y, float z) { vec3 r = {x, y, z}; return r; }
static inline vec3 v3add(vec3 a, vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline vec3 v3sub(vec3 a, vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline vec3 v3scale(vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline vec3 v3ma(vec3 a, vec3 b, float s) { return v3(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s); }
static inline float v3dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline vec3 v3cross(vec3 a, vec3 b) {
  return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v3len2(vec3 a) { return v3dot(a, a); }
static inline float v3len(vec3 a) { return sqrtf(v3dot(a, a)); }
static inline vec3 v3norm(vec3 a) {
  float l = sqrtf(v3dot(a, a));
  return l > 1e-6f ? v3(a.x / l, a.y / l, a.z / l) : v3(0, 0, 0);
}

typedef struct { float m[16]; } mat4; /* column major: m[col*4+row] */

void m4_identity(mat4 *r);
void m4_copy(mat4 *r, const mat4 *a);
void m4_mul(mat4 *r, const mat4 *a, const mat4 *b); /* r = a * b, r may alias a or b */
void m4_perspective(mat4 *r, float fovy_rad, float aspect, float znear, float zfar);
void m4_ortho(mat4 *r, float l, float rgt, float b, float t, float zn, float zf);
void m4_translate(mat4 *r, const mat4 *a, float x, float y, float z);
void m4_scale(mat4 *r, const mat4 *a, float sx, float sy, float sz);
void m4_rot_x(mat4 *r, float rad);
void m4_rot_y(mat4 *r, float rad);
void m4_rot_z(mat4 *r, float rad);
/* View matrix from eye + yaw/pitch (radians; yaw 0 looks toward -z, y is up). */
void m4_view(mat4 *r, vec3 eye, float yaw, float pitch);
/* Direction vector for a yaw/pitch pair. */
vec3 m4_dir(float yaw, float pitch);

vec3 m4_point(const mat4 *m, vec3 p);

typedef struct { float x, y, z, w; } plane4;
typedef struct { plane4 p[6]; } Frustum;

void frustum_from_mvp(Frustum *f, const mat4 *mvp);
bool frustum_sphere(const Frustum *f, vec3 c, float r);

#endif /* FOX_MAT_H */
