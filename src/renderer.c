#include "renderer.h"
#include "atlas.h"
#include "cfg.h"
#include "mesher.h"
#include "player.h"
#include "font.h"
#include "gl.h"
#include "util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One program for terrain, sky, creatures, particles and the HUD. */
static const char *FOX_VS =
    "attribute vec3 aPos;\n"
    "attribute vec2 aUV;\n"
    "attribute float aShade;\n"
    "attribute vec4 aTint;\n"
    "uniform mat4 uMVP;\n"
    "uniform vec3 uOrigin;\n"
    "uniform vec3 uEye;\n"
    "uniform float uFogDensity;\n"
    "uniform float uFogOn;\n"
    "uniform float uLight;\n"
    "varying vec2 vUV;\n"
    "varying float vLight;\n"
    "varying float vFog;\n"
    "varying vec4 vTint;\n"
    "void main() {\n"
    "  vTint = aTint;\n"
    "  vec3 wp = aPos + uOrigin;\n"
    "  gl_Position = uMVP * vec4(wp, 1.0);\n"
    "  vUV = aUV;\n"
    "  vLight = aShade * uLight;\n"
    "  vec3 dv = wp - uEye;\n"
    "  float d = length(dv);\n"
    "  /* uFogOn gates whether fog is applied at all: off must leave the colour alone,\n"
    "     not mean 'fully fogged'. */\n"
    "  vFog = uFogOn > 0.5 ? clamp(exp2(-d * d * uFogDensity), 0.0, 1.0) : 1.0;\n"
    "}\n";

static const char *FOX_FS =
    "precision mediump float;\n"
    "varying vec2 vUV;\n"
    "varying float vLight;\n"
    "varying float vFog;\n"
    "varying vec4 vTint;\n"
    "uniform sampler2D uTex;\n"
    "uniform vec4 uTint;\n"
    "uniform vec3 uFogColor;\n"
    "uniform float uCut;\n"
    "uniform float uUseTint;\n"
    "void main() {\n"
    "  vec4 c = texture2D(uTex, vUV);\n"
    "  if (c.a < uCut) discard;\n"
    "  vec4 t = (uUseTint > 0.5) ? vTint : uTint;\n"
    "  vec3 rgb = c.rgb * vLight * t.rgb;\n"
    "#ifdef FOXDBG_NOFOG\n"
    "  gl_FragColor = vec4(rgb, c.a * t.a);\n"
    "  return;\n"
    "#endif\n"
    "  gl_FragColor = vec4(mix(uFogColor, rgb, vFog), c.a * t.a);\n"
    "}\n";

/* ---------------------------------------------------------------- utilities */

void sky_update(Sky *s, float day, bool enabled) {
  s->day = day - floorf(day);
  float sun = sinf(s->day * 6.2831853f - 1.5708f); /* -1 at midnight, +1 at noon */
  float dayness = fox_smooth_between(-0.12f, 0.22f, sun);
  s->day_visible = dayness;
  float light = enabled ? fox_lerp(0.30f, 1.0f, dayness) : 1.0f;
  s->light = light;

  vec3 day_fog = v3(0.72f, 0.82f, 0.92f);
  vec3 night_fog = v3(0.05f, 0.07f, 0.13f);
  float dusk_r = 1.0f - fabsf(sun - 0.05f) * 2.2f;
  dusk_r = fox_clampf(dusk_r, 0.0f, 1.0f);
  vec3 f = v3(fox_lerp(night_fog.x, day_fog.x, dayness), fox_lerp(night_fog.y, day_fog.y, dayness),
              fox_lerp(night_fog.z, day_fog.z, dayness));
  /* warm band along the horizon at dawn and dusk */
  s->fog_color = v3(fox_clampf(f.x + dusk_r * 0.20f, 0.0f, 1.0f),
                    fox_clampf(f.y + dusk_r * 0.08f, 0.0f, 1.0f), fox_clampf(f.z - dusk_r * 0.06f, 0.0f, 1.0f));
  s->fog_density = 1.0f / (95.0f * 95.0f);
}

void camera_from_player(Camera *cam, const vec3 head, float yaw, float pitch, bool third_person,
                        float orbit_dist, float orbit_height, const World *w, float aspect) {
  cam->fov_deg = cfg.fov_deg;
  cam->yaw = yaw;
  cam->pitch = pitch;
  cam->aspect = aspect;
  cam->near_p = 0.08f;
  cam->far_p = 260.0f;
  cam->third_person = third_person;

  if (!third_person) {
    cam->eye = head;
    cam->focus = v3add(head, m4_dir(yaw, pitch));
    return;
  }
  /* The orbit turns with the look, pitch included, as it always has. Looking
     straight ahead the back vector is horizontal, so the eye sits at exactly the
     first-person height and the orbit only moves back; looking down swings it up
     over the shoulders, never below the eye. */
  vec3 back = m4_dir(yaw, pitch);
  vec3 want = v3(head.x - back.x * orbit_dist, head.y + orbit_height - back.y * orbit_dist,
                 head.z - back.z * orbit_dist);

  /* pull the camera in when terrain or a building is in the way; water is not
     in the way, it is something the fox swims through */
  vec3 to_cam = v3sub(want, head);
  float dist = v3len(to_cam);
  if (dist > 0.01f) {
    vec3 dir = v3scale(to_cam, 1.0f / dist);
    vec3 hit;
    if (world_raycast(w, head, dir, dist, &hit, NULL, NULL, true)) {
      float allowed = v3len(v3sub(hit, head)) - 0.25f;
      if (allowed < 0.4f) allowed = 0.4f;
      want = v3ma(head, dir, allowed);
    }
  }
  cam->eye = want;
  cam->focus = head;
}

/* ------------------------------------------------------------------- setup */

bool renderer_init(Renderer *r, const World *w) {
  memset(r, 0, sizeof(*r));
  char err[1024] = {0};
  r->prog = gl_build_program(FOX_VS, FOX_FS, err, sizeof(err));
  if (!r->prog) return false;

  r->a_pos = gl_attr(r->prog, "aPos");
  r->a_uv = gl_attr(r->prog, "aUV");
  r->a_shade = gl_attr(r->prog, "aShade");
  r->a_tint = gl_attr(r->prog, "aTint");
  r->u_mvp = gl_loc(r->prog, "uMVP");
  r->u_origin = gl_loc(r->prog, "uOrigin");
  r->u_eye = gl_loc(r->prog, "uEye");
  r->u_fog_density = gl_loc(r->prog, "uFogDensity");
  r->u_fog_on = gl_loc(r->prog, "uFogOn");
  r->u_light = gl_loc(r->prog, "uLight");
  r->u_tint = gl_loc(r->prog, "uTint");
  r->u_fog_color = gl_loc(r->prog, "uFogColor");
  r->u_cut = gl_loc(r->prog, "uCut");
  r->u_use_tint = gl_loc(r->prog, "uUseTint");
  r->u_tex = gl_loc(r->prog, "uTex");

  glGenBuffers(1, &r->quad_vbo);
  glBindBuffer(GL_ARRAY_BUFFER, r->quad_vbo);
  glBufferData(GL_ARRAY_BUFFER, 4 * (GLsizeiptr)sizeof(QuadVertex), NULL, GL_DYNAMIC_DRAW);

  /* OpenGL ES 2.0 has no client-side arrays, so the quad index list is built once
   * on the GPU and shared by the sky, box and HUD passes. */
  uint32_t *qi = (uint32_t *)malloc((size_t)FOX_IBO_QUADS * 6 * sizeof(uint32_t));
  for (int q = 0; q < FOX_IBO_QUADS; ++q) {
    uint32_t b = (uint32_t)(q * 4);
    uint32_t *o = &qi[q * 6];
    o[0] = b; o[1] = b + 1; o[2] = b + 2;
    o[3] = b; o[4] = b + 2; o[5] = b + 3;
  }
  glGenBuffers(1, &r->quad_ibo);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->quad_ibo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(FOX_IBO_QUADS * 6 * sizeof(uint32_t)), qi,
               GL_STATIC_DRAW);
  free(qi);

  r->box_cap = 512; /* boxes; 24 verts each */
  glGenBuffers(1, &r->box_vbo);
  glBindBuffer(GL_ARRAY_BUFFER, r->box_vbo);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(r->box_cap * 24 * sizeof(QuadVertex)), NULL,
               GL_DYNAMIC_DRAW);

  r->gx = w->gx;
  r->chunk_count = w->gx * w->gz;
  r->chunks = (ChunkGpu *)calloc((size_t)r->chunk_count, sizeof(ChunkGpu));
  mesh_scratch_init(&r->scratch);

  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glEnable(GL_CULL_FACE);
  glCullFace(GL_BACK);
  glFrontFace(GL_CCW);
  /* Terrain draws with the tint array disabled: give the generic slot a white value so a
     stale or undefined generic can never darken it. */
  if (r->a_tint >= 0) glVertexAttrib4f((GLuint)r->a_tint, 1.0f, 1.0f, 1.0f, 1.0f);
  return true;
}

void renderer_free(Renderer *r) {
  if (r->chunks) {
    for (int i = 0; i < r->chunk_count; ++i) {
      ChunkGpu *g = &r->chunks[i];
      if (!g->valid) continue;
      GLuint v[6] = {g->vbo_s, g->ibo_s, g->vbo_w, g->ibo_w, g->vbo_g, g->ibo_g};
      glDeleteBuffers(6, v);
    }
    free(r->chunks);
  }
  if (r->quad_vbo) glDeleteBuffers(1, &r->quad_vbo);
  if (r->box_vbo) glDeleteBuffers(1, &r->box_vbo);
  if (r->quad_ibo) glDeleteBuffers(1, &r->quad_ibo);
  if (r->prog) glDeleteProgram(r->prog);
  mesh_scratch_free(&r->scratch);
  memset(r, 0, sizeof(*r));
}


void renderer_set_atlas(Renderer *r, GLuint atlas, GLuint font) {
  r->atlas = atlas;
  r->font = font;
}

GLuint renderer_atlas(const Renderer *r) { return r->atlas; }
GLuint renderer_font(const Renderer *r) { return r->font; }
GLuint renderer_program(const Renderer *r) { return r->prog; }
MeshScratch *renderer_scratch(Renderer *r) { return &r->scratch; }

/* ------------------------------------------------------------------- chunks */

void renderer_free_chunk(Renderer *r, int cx, int cz) {
  if (!r->chunks || cx < 0 || cz < 0) return;
  int idx = cz * r->gx + cx; /* the slot renderer_upload_chunk wrote */
  if (idx < 0 || idx >= r->chunk_count || !r->chunks[idx].valid) return;
  ChunkGpu *g = &r->chunks[idx];
  GLuint v[6] = {g->vbo_s, g->ibo_s, g->vbo_w, g->ibo_w, g->vbo_g, g->ibo_g};
  glDeleteBuffers(6, v);
  memset(g, 0, sizeof(*g));
}

void renderer_upload_chunk(Renderer *r, const World *w, int cx, int cz, MeshScratch *ms) {
  int idx = cz * w->gx + cx;
  if (idx < 0 || idx >= r->chunk_count) return;
  ChunkGpu *g = &r->chunks[idx];
  if (!g->valid) {
    glGenBuffers(6, &g->vbo_s);
    g->valid = true;
  }
  int ox = cx * CHUNK_XZ, oz = cz * CHUNK_XZ;

  glBindBuffer(GL_ARRAY_BUFFER, g->vbo_s);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ms->solid.vcount * (int)sizeof(MeshVertex)), NULL,
               GL_STATIC_DRAW);
  if (ms->solid.vcount)
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ms->solid.vcount * (int)sizeof(MeshVertex)), ms->solid.v,
                 GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo_s);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ms->solid.icount * (int)sizeof(uint32_t)), NULL,
               GL_STATIC_DRAW);
  if (ms->solid.icount)
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ms->solid.icount * (int)sizeof(uint32_t)),
                 ms->solid.i, GL_STATIC_DRAW);
  g->n_solid = ms->solid.icount;

  glBindBuffer(GL_ARRAY_BUFFER, g->vbo_g);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ms->glass.vcount * (int)sizeof(MeshVertex)), NULL,
               GL_STATIC_DRAW);
  if (ms->glass.vcount)
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ms->glass.vcount * (int)sizeof(MeshVertex)),
                 ms->glass.v, GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo_g);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ms->glass.icount * (int)sizeof(uint32_t)), NULL,
               GL_STATIC_DRAW);
  if (ms->glass.icount)
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ms->glass.icount * (int)sizeof(uint32_t)),
                 ms->glass.i, GL_STATIC_DRAW);
  g->n_glass = ms->glass.icount;

  glBindBuffer(GL_ARRAY_BUFFER, g->vbo_w);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ms->water.vcount * (int)sizeof(MeshVertex)), NULL,
               GL_STATIC_DRAW);
  if (ms->water.vcount)
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(ms->water.vcount * (int)sizeof(MeshVertex)), ms->water.v,
                 GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo_w);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ms->water.icount * (int)sizeof(uint32_t)), NULL,
               GL_STATIC_DRAW);
  if (ms->water.icount)
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ms->water.icount * (int)sizeof(uint32_t)),
                 ms->water.i, GL_STATIC_DRAW);
  g->n_water = ms->water.icount;

  int miny = ms->min_y > ms->max_y ? 0 : ms->min_y;
  int maxy = fox_maxi(ms->max_y, miny + 1);
  g->cx = (float)ox + CHUNK_XZ * 0.5f;
  g->cz = (float)oz + CHUNK_XZ * 0.5f;
  g->cy = 0.5f * (float)(miny + maxy);
  float dy = 0.5f * (float)(maxy - miny);
  g->radius = sqrtf(2.0f * (CHUNK_XZ * 0.5f) * (CHUNK_XZ * 0.5f) + dy * dy);
}

/* --------------------------------------------------------------- draw state */

static void set_common(Renderer *r, const mat4 *mvp_unused, const mat4 *mvp, const vec3 *eye,
                       const Sky *sky, bool fog_on) {
  (void)mvp_unused;
  glUniformMatrix4fv(r->u_mvp, 1, GL_FALSE, mvp->m);
  glUniform3f(r->u_eye, eye->x, eye->y, eye->z);
  glUniform1f(r->u_fog_density, sky ? sky->fog_density : 0.0f);
  glUniform1f(r->u_fog_on, fog_on ? 1.0f : 0.0f);
  glUniform1f(r->u_light, sky ? sky->light : 1.0f);
  if (sky) glUniform3f(r->u_fog_color, sky->fog_color.x, sky->fog_color.y, sky->fog_color.z);
  else glUniform3f(r->u_fog_color, 0.0f, 0.0f, 0.0f);
  glUniform4f(r->u_tint, 1.0f, 1.0f, 1.0f, 1.0f);
  glUniform1f(r->u_cut, 0.5f);
  glUniform1f(r->u_use_tint, 0.0f);
}

static void bind_one_attr(int loc, int n, int stride, intptr_t off) {
  if (loc < 0) return;
  glEnableVertexAttribArray((GLuint)loc);
  glVertexAttribPointer((GLuint)loc, n, GL_FLOAT, GL_FALSE, stride, (const void *)off);
}

static void bind_vertex_attrs(Renderer *r, int stride, intptr_t off_pos, intptr_t off_uv,
                              intptr_t off_shade) {
  bind_one_attr(r->a_pos, 3, stride, off_pos);
  bind_one_attr(r->a_uv, 2, stride, off_uv);
  bind_one_attr(r->a_shade, 1, stride, off_shade);
}

static void bind_quad_attrs(Renderer *r) {
  glEnableVertexAttribArray((GLuint)r->a_pos);
  glVertexAttribPointer(r->a_pos, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (const void *)0);
  glEnableVertexAttribArray((GLuint)r->a_uv);
  glVertexAttribPointer(r->a_uv, 2, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (const void *)offsetof(QuadVertex, u));
  glEnableVertexAttribArray((GLuint)r->a_shade);
  glVertexAttribPointer(r->a_shade, 1, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (const void *)offsetof(QuadVertex, shade));
  glEnableVertexAttribArray((GLuint)r->a_tint);
  glVertexAttribPointer(r->a_tint, 4, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (const void *)offsetof(QuadVertex, r));
  glUniform1f(r->u_use_tint, 1.0f);
}

static void draw_screen_quad(Renderer *r, int tile, float cx, float cy, float hw, float hh,
                             float tint_r, float tint_g, float tint_b, float tint_a) {
  float u0, v0, u1, v1;
  atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
  QuadVertex q[4];
  float xs[4] = {cx - hw, cx + hw, cx + hw, cx - hw};
  float ys[4] = {cy - hh, cy - hh, cy + hh, cy + hh};
  float us[4] = {u0, u1, u1, u0};
  float vs[4] = {v1, v1, v0, v0}; /* flip v so the tile reads upright on screen */
  for (int i = 0; i < 4; ++i) {
    q[i].x = xs[i];
    q[i].y = ys[i];
    q[i].z = 0.0f;
    q[i].u = us[i];
    q[i].v = vs[i];
    q[i].shade = 1.0f;
    q[i].r = tint_r;
    q[i].g = tint_g;
    q[i].b = tint_b;
    q[i].a = tint_a;
  }
  glBindBuffer(GL_ARRAY_BUFFER, r->quad_vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof(q), q, GL_DYNAMIC_DRAW);
  bind_quad_attrs(r);
  glUniform3f(r->u_origin, 0.0f, 0.0f, 0.0f);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->quad_ibo);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, (const void *)0);
}

/* Stars used to be one texture quad stretched over the whole screen, which glued
   them to the glass: panning the camera left the sky standing still while the sun
   and moon moved. This projects a fixed dome of directions through the real view
   matrix instead, so the stars swing overhead with the world, and batches every
   visible star into a single draw. */
#define STAR_COUNT 110
static void draw_star_dome(Renderer *r, const mat4 *vp, const Camera *cam, float day, float alpha) {
  static vec3 dir[STAR_COUNT];
  static float bright[STAR_COUNT];
  static bool built = false;
  if (!built) {
    FoxRng rng;
    rng_seed(&rng, 0x572A5ull);
    for (int i = 0; i < STAR_COUNT; ++i) {
      /* uniform over the upper hemisphere: sqrt keeps the dots off the pole.
         Clamping a full-sphere sample instead piles every star into a ring at
         the horizon, which reads as a smear, not a sky. */
      float u = sqrtf(rng_float(&rng)); /* height above horizon, [0,1] */
      float th = rng_float(&rng) * 6.2831853f;
      float s = sqrtf(fox_maxf(0.0f, 1.0f - u * u));
      dir[i] = v3(s * cosf(th), fox_maxf(0.05f, u), s * sinf(th));
      bright[i] = 0.55f + 0.45f * rng_float(&rng);
    }
    built = true;
  }

  /* the dome turns with the night, matching the sun and moon arc */
  float ang = day * 6.2831853f;
  float ca = cosf(ang), sa = sinf(ang);

  /* Every star is the centre texel of the solid white tile. (The very first
     atlas pixel is the red tile, so 0.5/ATLAS_PX would paint red stars.) */
  float wu0, wv0, wu1, wv1;
  atlas_tile_uv(TL_WHITE, &wu0, &wv0, &wu1, &wv1);
  const float tu = (wu0 + wu1) * 0.5f, tv = (wv0 + wv1) * 0.5f;

  QuadVertex q[STAR_COUNT * 6];
  int n = 0;
  for (int i = 0; i < STAR_COUNT; ++i) {
    /* rotate around x so east keeps east and the sky rises in the east */
    vec3 d = v3(dir[i].x, dir[i].y * ca - dir[i].z * sa, dir[i].y * sa + dir[i].z * ca);
    vec3 p = v3ma(cam->eye, d, 120.0f);
    float clip_x = vp->m[0] * p.x + vp->m[4] * p.y + vp->m[8] * p.z + vp->m[12];
    float clip_y = vp->m[1] * p.x + vp->m[5] * p.y + vp->m[9] * p.z + vp->m[13];
    float clip_w = vp->m[3] * p.x + vp->m[7] * p.y + vp->m[11] * p.z + vp->m[15];
    if (clip_w <= 0.0f) continue;
    float nx = clip_x / clip_w, ny = clip_y / clip_w;
    if (nx < -1.2f || nx > 1.2f || ny < -1.2f || ny > 1.2f) continue;

    /* a star is one or two pixels; scale the quad in NDC by the viewport */
    float px = 0.006f * bright[i];
    float hw = px / fox_maxf(0.2f, cam->aspect), hh = px;
    float a = alpha * bright[i];
    static const float dxs[4] = {-1, 1, 1, -1};
    static const float dys[4] = {-1, -1, 1, 1};
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; ++k) {
      int c = order[k];
      QuadVertex *mv = &q[n++];
      mv->x = nx + dxs[c] * hw;
      mv->y = ny + dys[c] * hh;
      mv->z = 0.0f;
      mv->u = tu;
      mv->v = tv;
      mv->shade = 1.0f;
      mv->r = mv->g = mv->b = 1.0f;
      mv->a = a;
    }
  }
  if (!n) return;

  glUseProgram(r->prog);
  glBindTexture(GL_TEXTURE_2D, r->atlas);
  glUniform1i(r->u_tex, 0);
  /* Stars are lights in the sky, not surfaces: shade them by full brightness or
     the night's own uLight dims them into invisibility. */
  glUniform1f(r->u_light, 1.0f);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  mat4 ndc;
  m4_identity(&ndc);
  glUniformMatrix4fv(r->u_mvp, 1, GL_FALSE, ndc.m);
  glUniform3f(r->u_origin, 0.0f, 0.0f, 0.0f);
  glBindBuffer(GL_ARRAY_BUFFER, r->quad_vbo);
  glBufferData(GL_ARRAY_BUFFER, n * sizeof(QuadVertex), q, GL_DYNAMIC_DRAW);
  bind_quad_attrs(r);
  glDrawArrays(GL_TRIANGLES, 0, n);
}

/* ------------------------------------------------------------------- world */

int renderer_draw_world(Renderer *r, const World *w, const Camera *cam, const Sky *sky) {
  int draws = 0;
  mat4 proj, view, vp;
  m4_perspective(&proj, cam->fov_deg * 0.0174532924f, cam->aspect, cam->near_p, cam->far_p);
  m4_view(&view, cam->eye, cam->yaw, cam->pitch);
  m4_mul(&vp, &proj, &view);

  Frustum fr;
  frustum_from_mvp(&fr, &vp);

  glUseProgram(r->prog);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, r->atlas);
  glUniform1i(r->u_tex, 0);
  set_common(r, NULL, &vp, &cam->eye, sky, true);

  /* --- sky: night gradient, day gradient over it, stars, sun and moon --- */
  glDisable(GL_DEPTH_TEST);
  glDepthMask(GL_FALSE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDisable(GL_CULL_FACE);

  /* Sky quads are authored in NDC, so they bypass the world matrix. Fog stays "off"
     by asking for zero density: the shader keeps the colour when vFog is 1. */
  /* The sky tiles are 32px gradients stretched over the screen; linear filtering turns
     the nearest-neighbour banding back into a smooth ramp. Restored below for terrain. */
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

  mat4 ndc;
  m4_identity(&ndc);
  glUniformMatrix4fv(r->u_mvp, 1, GL_FALSE, ndc.m);
  glUniform1f(r->u_fog_density, 0.0f);

  float dayness = sky ? sky->day_visible : 1.0f;
  draw_screen_quad(r, TL_SKY_NIGHT, 0, 0, 1, 1, 1, 1, 1, 1);
  draw_screen_quad(r, TL_SKY_DAY, 0, 0, 1, 1, 1, 1, 1, dayness);
  /* stars, sun and moon are emissive: draw them at full light (restored to the
   * night level again before the terrain below) */
  glUniform1f(r->u_light, 1.0f);
  if (dayness < 0.98f) {
    float star_a = (1.0f - dayness);
    draw_star_dome(r, &vp, cam, sky ? sky->day : 0.25f, star_a * star_a);
  }
  /* sun and moon ride the same arc */
  for (int body = 0; body < 2; ++body) {
    float ang = (body == 0) ? (sky ? sky->day : 0.25f) * 6.2831853f - 1.5708f
                            : (sky ? sky->day : 0.25f) * 6.2831853f + 1.5708f;
    vec3 dir = v3(cosf(ang) * 0.35f, sinf(ang), -1.0f);
    dir = v3norm(dir);
    vec3 p = v3ma(cam->eye, dir, 120.0f);
    float clip_x = vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12];
    float clip_y = vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13];
    float clip_w = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
    if (clip_w <= 0.0f) continue;
    float nx = clip_x / clip_w, ny = clip_y / clip_w;
    if (nx < -1.4f || nx > 1.4f || ny < -1.4f || ny > 1.4f) continue;
    float size = 0.10f;
    float hw = size / fox_maxf(0.2f, cam->aspect), hh = size;
    float a = (body == 0) ? dayness : (1.0f - dayness);
    if (a <= 0.02f) continue;
    draw_screen_quad(r, body == 0 ? TL_SUN : TL_MOON, nx, ny, hw, hh, 1, 1, 1, a);
    draws++;
  }
  draws += 3;

  /* Stars, sun and moon are lights in the sky: the star pass raised uLight to
   * 1.0 so the night cannot swallow them, and that must not leak into the
   * terrain. Without this restore, a frame with stars in view drew the whole
   * world at full brightness - it got brighter exactly when you looked up. */
  glUniform1f(r->u_light, sky ? sky->light : 1.0f);

  /* --- opaque chunks --- */
  glEnable(GL_DEPTH_TEST);
  glDepthMask(GL_TRUE);
  glDisable(GL_BLEND);
  glEnable(GL_CULL_FACE);
  glUniformMatrix4fv(r->u_mvp, 1, GL_FALSE, vp.m);
  glUniform1f(r->u_fog_density, sky ? sky->fog_density : 0.0f);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glUniform1f(r->u_cut, 0.5f);
  /* Terrain carries no per-vertex tint: sample the uniform tint instead, and make
     sure the disabled aTint attribute can never leak a black generic value in. */
  glUniform1f(r->u_use_tint, 0.0f);

  int order[512];
  int nord = 0;
  float dist2[512];
  float view_d = (float)w->spec->view_dist;
  for (int cz = 0; cz < w->gz; ++cz) {
    for (int cx = 0; cx < w->gx; ++cx) {
      ChunkGpu *g = &r->chunks[cz * w->gx + cx];
      if (!g->valid || (g->n_solid == 0 && g->n_water == 0 && g->n_glass == 0)) continue;
      vec3 c = v3(g->cx, g->cy, g->cz);
      float dx = c.x - cam->eye.x, dy = c.y - cam->eye.y, dz = c.z - cam->eye.z;
      float d2 = dx * dx + dy * dy + dz * dz;
      if (d2 > view_d * view_d) continue;
      if (!frustum_sphere(&fr, c, g->radius)) continue;
      if (nord < (int)(sizeof(order) / sizeof(order[0]))) {
        order[nord] = cz * w->gx + cx;
        dist2[nord] = d2;
        nord++;
      }
    }
  }
  /* front to back so the depth test rejects the far geometry */
  for (int i = 1; i < nord; ++i) {
    int ki = order[i];
    float kd = dist2[i];
    int j = i - 1;
    while (j >= 0 && dist2[j] > kd) {
      order[j + 1] = order[j];
      dist2[j + 1] = dist2[j];
      j--;
    }
    order[j + 1] = ki;
    dist2[j + 1] = kd;
  }

  for (int i = 0; i < nord; ++i) {
    ChunkGpu *g = &r->chunks[order[i]];
    if (g->n_solid == 0) continue;
    int cx = order[i] % w->gx, cz = order[i] / w->gx;
    glUniform3f(r->u_origin, (float)(cx * CHUNK_XZ), 0.0f, (float)(cz * CHUNK_XZ));
    glBindBuffer(GL_ARRAY_BUFFER, g->vbo_s);
    glDisableVertexAttribArray((GLuint)r->a_tint);
    bind_vertex_attrs(r, sizeof(MeshVertex), 0, offsetof(MeshVertex, u), offsetof(MeshVertex, shade));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo_s);
    glDrawElements(GL_TRIANGLES, g->n_solid, GL_UNSIGNED_INT, 0);
    draws++;
  }
  if (fox_log_verbose()) fox_log("opaque: %d draws so far", draws);

  /* --- glass: blended but depth-writing, so glass behind glass hides --- */
  if (true) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUniform1f(r->u_cut, 0.02f);
    for (int i = 0; i < nord; ++i) {
      ChunkGpu *g = &r->chunks[order[i]];
      if (g->n_glass == 0) continue;
      int cx = order[i] % w->gx, cz = order[i] / w->gx;
      glUniform3f(r->u_origin, (float)(cx * CHUNK_XZ), 0.0f, (float)(cz * CHUNK_XZ));
      glBindBuffer(GL_ARRAY_BUFFER, g->vbo_g);
      glDisableVertexAttribArray((GLuint)r->a_tint);
      bind_vertex_attrs(r, sizeof(MeshVertex), 0, offsetof(MeshVertex, u), offsetof(MeshVertex, shade));
      glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo_g);
      glDrawElements(GL_TRIANGLES, g->n_glass, GL_UNSIGNED_INT, 0);
      draws++;
    }
    glDisable(GL_BLEND);
  }

  /* --- water: blended, no depth writes, internal faces already culled --- */
  if (true) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glUniform1f(r->u_cut, 0.02f);
    for (int i = 0; i < nord; ++i) {
      ChunkGpu *g = &r->chunks[order[i]];
      if (g->n_water == 0) continue;
      int cx = order[i] % w->gx, cz = order[i] / w->gx;
      glUniform3f(r->u_origin, (float)(cx * CHUNK_XZ), 0.0f, (float)(cz * CHUNK_XZ));
      glBindBuffer(GL_ARRAY_BUFFER, g->vbo_w);
      glDisableVertexAttribArray((GLuint)r->a_tint);
      bind_vertex_attrs(r, sizeof(MeshVertex), 0, offsetof(MeshVertex, u), offsetof(MeshVertex, shade));
      glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->ibo_w);
      glDrawElements(GL_TRIANGLES, g->n_water, GL_UNSIGNED_INT, 0);
      draws++;
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
  }
  return draws;
}

/* ------------------------------------------------------------------- boxes */

#define MAX_BOXES 512
static QuadVertex g_box_verts[MAX_BOXES * 24];
static int g_box_n = 0;

void renderer_boxes_reset(Renderer *r) {
  (void)r;
  g_box_n = 0;
}

static const float k_box_face_shade[6] = {0.78f, 0.78f, 1.0f, 0.5f, 0.88f, 0.88f};
static const float k_box_local[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1},  {-1, -1, 1},
                                        {-1, 1, -1},  {1, 1, -1},  {1, 1, 1},   {-1, 1, 1}};
static const int k_box_face[6][4] = {{1, 5, 6, 2}, {0, 3, 7, 4}, {4, 7, 6, 5},
                                     {0, 1, 2, 3}, {2, 6, 7, 3}, {0, 4, 5, 1}};
static const float k_box_u[4] = {0, 1, 1, 0};
static const float k_box_v[4] = {1, 1, 0, 0};

bool renderer_box(Renderer *r, const BoxInst *b) {
  (void)r;
  if (g_box_n + 24 > MAX_BOXES * 24) return false;
  float u0, v0, u1, v1;
  atlas_tile_uv(b->tile, &u0, &v0, &u1, &v1);
  float cs = cosf(b->yaw), sn = sinf(b->yaw);
  /* Pitch first (around the local x axis), then yaw, matching the order the
   * rigs tilt head parts: without the pitch here a tilted head would only
   * slide its boxes along an arc and the parts would shear against each
   * other instead of turning as one. */
  float cp = cosf(b->pitch), sp = sinf(b->pitch);

  float px[8], py[8], pz[8];
  for (int i = 0; i < 8; ++i) {
    float lx = k_box_local[i][0] * b->hx;
    float ly = k_box_local[i][1] * b->hy, lz = k_box_local[i][2] * b->hz;
    float ry = ly * cp - lz * sp, rz = ly * sp + lz * cp;
    px[i] = b->x + (lx * cs - rz * sn);
    pz[i] = b->z + (lx * sn + rz * cs);
    py[i] = b->y + ry;
  }

  for (int f = 0; f < 6; ++f) {
    float shade = k_box_face_shade[f];
    for (int k = 0; k < 4; ++k) {
      int ci = k_box_face[f][k];
      QuadVertex *mv = &g_box_verts[g_box_n++];
      mv->x = px[ci];
      mv->y = py[ci];
      mv->z = pz[ci];
      mv->u = k_box_u[k] ? u1 : u0;
      mv->v = k_box_v[k] ? v1 : v0;
      mv->shade = shade;
      mv->r = b->r;
      mv->g = b->g;
      mv->b = b->b;
      mv->a = b->a;
    }
  }
  return true;
}

int renderer_draw_boxes(Renderer *r, const mat4 *mvp, const vec3 *eye, const Sky *sky) {
  int boxes = g_box_n / 24;
  if (boxes < 1) return 0;
  glUseProgram(r->prog);
  glBindTexture(GL_TEXTURE_2D, r->atlas);
  glUniform1i(r->u_tex, 0);
  set_common(r, NULL, mvp, eye, sky, true);
  glUniform3f(r->u_origin, 0.0f, 0.0f, 0.0f);
  glUniform1f(r->u_cut, 0.5f);

  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  glBindBuffer(GL_ARRAY_BUFFER, r->box_vbo);
  int bytes = g_box_n * (int)sizeof(QuadVertex);
  if (bytes > r->box_cap * 24 * (int)sizeof(QuadVertex)) {
    while (r->box_cap * 24 * (int)sizeof(QuadVertex) < bytes) r->box_cap *= 2;
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(r->box_cap * 24 * (int)sizeof(QuadVertex)), NULL,
                 GL_DYNAMIC_DRAW);
  }
  glBufferData(GL_ARRAY_BUFFER, bytes, g_box_verts, GL_DYNAMIC_DRAW);
  bind_quad_attrs(r);

  if (boxes > FOX_IBO_QUADS / 6) boxes = FOX_IBO_QUADS / 6;
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->quad_ibo);
  glDrawElements(GL_TRIANGLES, boxes * 36, GL_UNSIGNED_INT, (const void *)0);
  glDisable(GL_BLEND);
  return 1;
}

/* Draw the box outline around the voxel the player is aiming at. */
/* The selection outline, drawn as twelve camera-facing ribbons instead of GL_LINES.
   A line is one pixel wide on every GLES2 device that matters and cannot be widened
   portably, which left the target block barely marked; a ribbon is a pair of
   triangles stretched along each cube edge and pushed out toward the eye, so its
   width on screen stays readable at any distance.
   `boxes` is a list of {x0,x1,y0,y1,z0,z1} cell-local extents from
   world_shape_bounds, one wire frame per box, so a slab, a fence or a lantern
   gets an outline that fits the drawn shape instead of the whole cell. NULL or
   nbox 0 falls back to the unit cube. */
int renderer_draw_highlight(Renderer *r, const mat4 *mvp, const vec3 *eye, const Sky *sky, int bx,
                            int by, int bz, const float *boxes, int nbox) {
  static QuadVertex quads[SHAPE_BOUNDS_MAX * 72]; /* 12 edges x 2 triangles x 3 corners */
  static const int e[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7},
                               {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  static const float cp[8][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
                                 {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}};
  const float hw = 0.013f; /* ribbon half width in blocks */
  const float pad = 0.002f;
  vec3 base = v3((float)bx, (float)by, (float)bz);
  if (nbox < 1 || nbox > SHAPE_BOUNDS_MAX) nbox = 1;

  int n = 0;
  for (int bi = 0; bi < nbox; ++bi) {
    const float *b = boxes ? &boxes[bi * 6] : NULL;
    /* corner extent along each axis: min and max of this box */
    float lo[3], hi[3];
    if (b) {
      lo[0] = b[0]; hi[0] = b[1];
      lo[1] = b[2]; hi[1] = b[3];
      lo[2] = b[4]; hi[2] = b[5];
    } else {
      lo[0] = lo[1] = lo[2] = 0.0f;
      hi[0] = hi[1] = hi[2] = 1.0f;
    }
    for (int i = 0; i < 12; ++i) {
      vec3 a = v3add(base,
                     v3(lo[0] + (cp[e[i][0]][0] ? hi[0] - lo[0] : 0.0f) - pad,
                        lo[1] + (cp[e[i][0]][1] ? hi[1] - lo[1] : 0.0f) - pad,
                        lo[2] + (cp[e[i][0]][2] ? hi[2] - lo[2] : 0.0f) - pad));
      vec3 bpt = v3add(base,
                       v3(lo[0] + (cp[e[i][1]][0] ? hi[0] - lo[0] : 0.0f) - pad,
                          lo[1] + (cp[e[i][1]][1] ? hi[1] - lo[1] : 0.0f) - pad,
                          lo[2] + (cp[e[i][1]][2] ? hi[2] - lo[2] : 0.0f) - pad));

      /* The ribbon faces the eye: push its corners out along the edge-to-eye
         direction so it never turns edge-on and vanishes. */
      vec3 mid = v3scale(v3add(a, bpt), 0.5f);
      vec3 to_eye = v3norm(v3sub(*eye, mid));
      vec3 dir = v3norm(v3sub(bpt, a));
      vec3 side = v3norm(v3cross(dir, to_eye));
      vec3 off = v3scale(side, hw);
      /* A ribbon seen exactly along its own length has no area; nudge the
         endpoints along the edge so the two end caps keep some width. */
      vec3 ext = v3scale(dir, hw * 0.5f);

      static const int order[6][2] = {{-1, -1}, {-1, 1}, {1, 1}, {-1, -1}, {1, 1}, {1, -1}};
      for (int k = 0; k < 6; ++k) {
        QuadVertex *mv = &quads[n++];
        vec3 p = order[k][0] < 0 ? a : bpt;
        p = v3add(p, v3scale(ext, (float)order[k][0]));
        p = v3add(p, v3scale(off, (float)order[k][1]));
        mv->x = p.x;
        mv->y = p.y;
        mv->z = p.z;
        /* the centre texel of the solid white tile (atlas pixel 0 is the red
           tile, so the old 0.5/ATLAS_PX shortcut read red, not white) */
        float hu0, hv0, hu1, hv1;
        atlas_tile_uv(TL_WHITE, &hu0, &hv0, &hu1, &hv1);
        mv->u = (hu0 + hu1) * 0.5f;
        mv->v = (hv0 + hv1) * 0.5f;
        mv->shade = 1.0f;
        mv->r = mv->g = mv->b = 0.02f;
        mv->a = 0.55f;
      }
    }
  }

  glUseProgram(r->prog);
  glBindTexture(GL_TEXTURE_2D, r->atlas);
  glUniform1i(r->u_tex, 0);
  set_common(r, NULL, mvp, eye, sky, true);
  /* Ribbons are world-space geometry here, so the shader must not re-offset. */
  glUniform3f(r->u_origin, 0.0f, 0.0f, 0.0f);
  glUniform1f(r->u_cut, 0.01f);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDisable(GL_CULL_FACE); /* half the ribbons wind backwards by construction */
  glBindBuffer(GL_ARRAY_BUFFER, r->quad_vbo);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof(QuadVertex)), quads, GL_DYNAMIC_DRAW);
  bind_quad_attrs(r);
  glDrawArrays(GL_TRIANGLES, 0, n);
  glEnable(GL_CULL_FACE);
  glDisable(GL_BLEND);
  return 1;
}
