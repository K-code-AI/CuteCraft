#include "mat.h"

#include <string.h>

void m4_identity(mat4 *r) {
  memset(r->m, 0, sizeof(r->m));
  r->m[0] = r->m[5] = r->m[10] = r->m[15] = 1.0f;
}

void m4_copy(mat4 *r, const mat4 *a) { memcpy(r->m, a->m, sizeof(r->m)); }

void m4_mul(mat4 *r, const mat4 *a, const mat4 *b) {
  mat4 t;
  for (int c = 0; c < 4; ++c) {
    for (int rw = 0; rw < 4; ++rw) {
      float s = 0.0f;
      for (int k = 0; k < 4; ++k) s += a->m[k * 4 + rw] * b->m[c * 4 + k];
      t.m[c * 4 + rw] = s;
    }
  }
  *r = t;
}

void m4_perspective(mat4 *r, float fovy_rad, float aspect, float znear, float zfar) {
  float f = 1.0f / tanf(fovy_rad * 0.5f);
  memset(r->m, 0, sizeof(r->m));
  r->m[0] = f / (aspect > 0.0001f ? aspect : 0.0001f);
  r->m[5] = f;
  r->m[10] = (zfar + znear) / (znear - zfar);
  r->m[11] = -1.0f;
  r->m[14] = (2.0f * zfar * znear) / (znear - zfar);
}

void m4_ortho(mat4 *r, float l, float rgt, float b, float t, float zn, float zf) {
  memset(r->m, 0, sizeof(r->m));
  r->m[0] = 2.0f / (rgt - l);
  r->m[5] = 2.0f / (t - b);
  r->m[10] = -2.0f / (zf - zn);
  r->m[12] = -(rgt + l) / (rgt - l);
  r->m[13] = -(t + b) / (t - b);
  r->m[14] = -(zf + zn) / (zf - zn);
  r->m[15] = 1.0f;
}

void m4_translate(mat4 *r, const mat4 *a, float x, float y, float z) {
  mat4 t = *a;
  for (int rw = 0; rw < 4; ++rw) {
    t.m[12 + rw] = a->m[rw] * x + a->m[4 + rw] * y + a->m[8 + rw] * z + a->m[12 + rw];
  }
  *r = t;
}

void m4_scale(mat4 *r, const mat4 *a, float sx, float sy, float sz) {
  mat4 t = *a;
  for (int rw = 0; rw < 4; ++rw) {
    t.m[0 + rw] = a->m[0 + rw] * sx;
    t.m[4 + rw] = a->m[4 + rw] * sy;
    t.m[8 + rw] = a->m[8 + rw] * sz;
  }
  *r = t;
}

/* Stored column-major as m[col*4+row]; written out explicitly to avoid clever bugs. */
void m4_rot_x(mat4 *r, float a) {
  float c = cosf(a), s = sinf(a);
  memset(r->m, 0, sizeof(r->m));
  r->m[0] = 1.0f; r->m[5] = c; r->m[6] = s; r->m[9] = -s; r->m[10] = c; r->m[15] = 1.0f;
}

void m4_rot_y(mat4 *r, float a) {
  float c = cosf(a), s = sinf(a);
  memset(r->m, 0, sizeof(r->m));
  r->m[0] = c; r->m[2] = -s; r->m[5] = 1.0f; r->m[8] = s; r->m[10] = c; r->m[15] = 1.0f;
}

void m4_rot_z(mat4 *r, float a) {
  float c = cosf(a), s = sinf(a);
  memset(r->m, 0, sizeof(r->m));
  r->m[0] = c; r->m[1] = s; r->m[4] = -s; r->m[5] = c; r->m[10] = 1.0f; r->m[15] = 1.0f;
}

vec3 m4_dir(float yaw, float pitch) {
  float cp = cosf(pitch);
  return v3(-sinf(yaw) * cp, sinf(pitch), -cosf(yaw) * cp);
}

void m4_view(mat4 *r, vec3 eye, float yaw, float pitch) {
  vec3 f = m4_dir(yaw, pitch);
  vec3 s = v3norm(v3cross(f, v3(0, 1, 0)));
  vec3 u = v3cross(s, f);
  mat4 v;
  memset(v.m, 0, sizeof(v.m));
  v.m[0] = s.x;  v.m[4] = s.y;  v.m[8] = s.z;
  v.m[1] = u.x;  v.m[5] = u.y;  v.m[9] = u.z;
  v.m[2] = -f.x; v.m[6] = -f.y; v.m[10] = -f.z;
  v.m[15] = 1.0f;
  v.m[12] = -v3dot(s, eye);
  v.m[13] = -v3dot(u, eye);
  v.m[14] = v3dot(f, eye);
  *r = v;
}

vec3 m4_point(const mat4 *m, vec3 p) {
  vec3 r;
  r.x = m->m[0] * p.x + m->m[4] * p.y + m->m[8] * p.z + m->m[12];
  r.y = m->m[1] * p.x + m->m[5] * p.y + m->m[9] * p.z + m->m[13];
  r.z = m->m[2] * p.x + m->m[6] * p.y + m->m[10] * p.z + m->m[14];
  return r;
}

static plane4 mkplane(float a, float b, float c, float d) {
  float l = sqrtf(a * a + b * b + c * c);
  if (l < 1e-9f) l = 1e-9f;
  plane4 p = {a / l, b / l, c / l, d / l};
  return p;
}

void frustum_from_mvp(Frustum *f, const mat4 *m) {
  /* rows of the combined matrix give the six planes */
  const float *e = m->m;
#define ROW(rw, c) e[(c) * 4 + (rw)]
  f->p[0] = mkplane(ROW(3, 0) + ROW(0, 0), ROW(3, 1) + ROW(0, 1), ROW(3, 2) + ROW(0, 2), ROW(3, 3) + ROW(0, 3)); /* left  */
  f->p[1] = mkplane(ROW(3, 0) - ROW(0, 0), ROW(3, 1) - ROW(0, 1), ROW(3, 2) - ROW(0, 2), ROW(3, 3) - ROW(0, 3)); /* right */
  f->p[2] = mkplane(ROW(3, 0) + ROW(1, 0), ROW(3, 1) + ROW(1, 1), ROW(3, 2) + ROW(1, 2), ROW(3, 3) + ROW(1, 3)); /* bottom*/
  f->p[3] = mkplane(ROW(3, 0) - ROW(1, 0), ROW(3, 1) - ROW(1, 1), ROW(3, 2) - ROW(1, 2), ROW(3, 3) - ROW(1, 3)); /* top   */
  f->p[4] = mkplane(ROW(3, 0) + ROW(2, 0), ROW(3, 1) + ROW(2, 1), ROW(3, 2) + ROW(2, 2), ROW(3, 3) + ROW(2, 3)); /* near  */
  f->p[5] = mkplane(ROW(3, 0) - ROW(2, 0), ROW(3, 1) - ROW(2, 1), ROW(3, 2) - ROW(2, 2), ROW(3, 3) - ROW(2, 3)); /* far   */
#undef ROW
}

bool frustum_sphere(const Frustum *f, vec3 c, float r) {
  for (int i = 0; i < 6; ++i) {
    if (f->p[i].x * c.x + f->p[i].y * c.y + f->p[i].z * c.z + f->p[i].w < -r) return false;
  }
  return true;
}
