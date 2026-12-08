#include "hud.h"
#include "atlas.h"
#include "font.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

#define HUD_MAX_QUADS FOX_IBO_QUADS

void hud_init(Hud *h) {
  memset(h, 0, sizeof(*h));
  h->cap = HUD_MAX_QUADS * 4;
  h->v = (QuadVertex *)malloc((size_t)h->cap * sizeof(QuadVertex));
  h->n = 0;
  h->tex_kind = 0;
  glGenBuffers(1, &h->vbo);
  glBindBuffer(GL_ARRAY_BUFFER, h->vbo);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(h->cap * sizeof(QuadVertex) / 4), NULL, GL_DYNAMIC_DRAW);
}

void hud_free(Hud *h) {
  free(h->v);
  if (h->vbo) glDeleteBuffers(1, &h->vbo);
  memset(h, 0, sizeof(*h));
}

static void hud_flush(Hud *h) {
  if (h->n < 3 || !h->r) return;
  Renderer *r = h->r;
  glUseProgram(r->prog);
  GLuint tex = (h->tex_kind == 0) ? r->font : r->atlas;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex);
  glUniform1i(r->u_tex, 0);
  glUniformMatrix4fv(r->u_mvp, 1, GL_FALSE, h->proj.m);
  glUniform3f(r->u_origin, 0.0f, 0.0f, 0.0f);
  glUniform3f(r->u_eye, 0.0f, 0.0f, 0.0f);
  glUniform1f(r->u_fog_density, 0.0f);
  glUniform1f(r->u_fog_on, 0.0f);
  glUniform1f(r->u_light, 1.0f);
  glUniform3f(r->u_fog_color, 0.0f, 0.0f, 0.0f);
  glUniform4f(r->u_tint, 1.0f, 1.0f, 1.0f, 1.0f);
  glUniform1f(r->u_use_tint, 1.0f);
  glUniform1f(r->u_cut, 0.25f);

  glDisable(GL_DEPTH_TEST);
  glDepthMask(GL_FALSE);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  glBindBuffer(GL_ARRAY_BUFFER, h->vbo);
  int bytes = h->n * (int)sizeof(QuadVertex);
  glBufferData(GL_ARRAY_BUFFER, bytes, h->v, GL_DYNAMIC_DRAW);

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

  int quads = h->n / 4;
  if (quads > FOX_IBO_QUADS) quads = FOX_IBO_QUADS;
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->quad_ibo);
  glDrawElements(GL_TRIANGLES, quads * 6, GL_UNSIGNED_INT, (const void *)0);

  glEnable(GL_DEPTH_TEST);
  glDepthMask(GL_TRUE);
  glEnable(GL_CULL_FACE);
  glDisable(GL_BLEND);
  h->n = 0;
}

void hud_begin(Hud *h, Renderer *r, int screen_w, int screen_h) {
  h->r = r;
  h->w = screen_w > 0 ? screen_w : 1;
  h->h = screen_h > 0 ? screen_h : 1;
  h->n = 0;
  h->tex_kind = 0;
  m4_ortho(&h->proj, 0.0f, (float)h->w, (float)h->h, 0.0f, -1.0f, 1.0f);
}

void hud_use_font(Hud *h) {
  if (h->tex_kind != 0) hud_flush(h);
  h->tex_kind = 0;
}

void hud_use_atlas(Hud *h) {
  if (h->tex_kind != 1) hud_flush(h);
  h->tex_kind = 1;
}

void hud_end(Hud *h) { hud_flush(h); }

static QuadVertex *hud_push_quad(Hud *h, float x, float y, float w, float hh, float u0, float v0,
                                 float u1, float v1, float r, float g, float b, float a) {
  if (!h->v || h->n + 4 > h->cap) return NULL;
  QuadVertex *q = &h->v[h->n];
  float xs[4] = {x, x + w, x + w, x};
  float ys[4] = {y, y, y + hh, y + hh};
  float us[4] = {u0, u1, u1, u0};
  float vs[4] = {v0, v0, v1, v1};
  for (int i = 0; i < 4; ++i) {
    q[i].x = xs[i];
    q[i].y = ys[i];
    q[i].z = 0.0f;
    q[i].u = us[i];
    q[i].v = vs[i];
    q[i].shade = 1.0f;
    q[i].r = r;
    q[i].g = g;
    q[i].b = b;
    q[i].a = a;
  }
  h->n += 4;
  return q;
}

int hud_text_width(const char *s, int scale) {
  int n = 0;
  for (const char *p = s; *p; ++p) n++;
  return n * FONT_CELL_W * scale;
}

static void hud_text_raw(Hud *h, const char *s, int x, int y, int scale, float r, float g, float b,
                         float a) {
  if (scale < 1) scale = 1;
  int cx = x;
  for (const char *p = s; *p; ++p) {
    char c = *p;
    if (c == '\n') {
      cx = x;
      y += 9 * scale;
      continue;
    }
    if (c == ' ') {
      cx += FONT_CELL_W * scale;
      continue;
    }
    float u0, v0, u1, v1;
    font_glyph_uv(c, &u0, &v0, &u1, &v1);
    hud_push_quad(h, (float)cx, (float)y, 5.0f * scale, 7.0f * scale, u0, v0, u1, v1, r, g, b, a);
    cx += FONT_CELL_W * scale;
  }
}

void hud_text(Hud *h, const char *s, int x, int y, int scale, float r, float g, float b, float a) {
  hud_use_font(h);
  hud_text_raw(h, s, x, y, scale, r, g, b, a);
}

void hud_text_shadow(Hud *h, const char *s, int x, int y, int scale, float r, float g, float b,
                     float a) {
  hud_use_font(h);
  hud_text_raw(h, s, x + scale, y + scale, scale, 0.0f, 0.0f, 0.0f, a * 0.65f);
  hud_text_raw(h, s, x, y, scale, r, g, b, a);
}

void hud_text_centered(Hud *h, const char *s, int cy, int scale, float r, float g, float b, float a) {
  hud_use_font(h);
  int w = hud_text_width(s, scale);
  hud_text_raw(h, s, (h->w - w) / 2, cy, scale, r, g, b, a);
}

void hud_rect(Hud *h, int x, int y, int w, int hh, float r, float g, float b, float a) {
  /* solid colour comes from the white tile of the world atlas */
  float u0, v0, u1, v1;
  hud_use_atlas(h);
  atlas_tile_uv(TL_WHITE, &u0, &v0, &u1, &v1);
  hud_push_quad(h, (float)x, (float)y, (float)w, (float)hh, u0 + 0.002f, v0 + 0.002f,
                u0 + 0.004f, v0 + 0.004f, r, g, b, a);
}

void hud_frame_rect(Hud *h, int x, int y, int w, int hh, int t, float r, float g, float b, float a) {
  hud_rect(h, x, y, w, t, r, g, b, a);
  hud_rect(h, x, y + hh - t, w, t, r, g, b, a);
  hud_rect(h, x, y + t, t, hh - 2 * t, r, g, b, a);
  hud_rect(h, x + w - t, y + t, t, hh - 2 * t, r, g, b, a);
}

void hud_tile(Hud *h, int tile, int x, int y, int w, int hh, float a) {
  float u0, v0, u1, v1;
  atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
  hud_use_atlas(h);
  hud_push_quad(h, (float)x, (float)y, (float)w, (float)hh, u0, v0, u1, v1, 1.0f, 1.0f, 1.0f, a);
}

/* Same, but only a tx..tx+tw / ty..ty+th pixel window of the tile. The
 * inventory icons need this: a stair or slab icon is built from matching
 * pieces of one material tile so the texture stays continuous. */
void hud_tile_sub(Hud *h, int tile, int tx, int ty, int tw, int th, int x, int y, int w, int hh,
                  float a) {
  float s = 1.0f / (float)ATLAS_PX;
  float bu = (float)(tile % ATLAS_GRID) * (float)ATLAS_TILE;
  float bv = (float)(tile / ATLAS_GRID) * (float)ATLAS_TILE;
  float u0 = (bu + tx + 0.5f) * s, v0 = (bv + ty + 0.5f) * s;
  float u1 = (bu + tx + tw - 0.5f) * s, v1 = (bv + ty + th - 0.5f) * s;
  hud_use_atlas(h);
  hud_push_quad(h, (float)x, (float)y, (float)w, (float)hh, u0, v0, u1, v1, 1.0f, 1.0f, 1.0f, a);
}
