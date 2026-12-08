/* CuteCraft - heads-up display.
 *
 * Text comes from the baked 5x7 font, icons from the world atlas. Everything
 * batches into one vertex list so the whole HUD costs at most two draw calls.
 */
#ifndef FOX_HUD_H
#define FOX_HUD_H

#include "renderer.h"
#include <stdbool.h>

typedef struct Hud {
  QuadVertex *v;
  int n, cap;
  int tex_kind; /* 0 = font, 1 = atlas */
  GLuint vbo;
  int w, h;
  mat4 proj;
  Renderer *r;
} Hud;

void hud_init(Hud *h);
void hud_free(Hud *h);
void hud_begin(Hud *h, Renderer *r, int screen_w, int screen_h);
void hud_use_font(Hud *h);
void hud_use_atlas(Hud *h);
void hud_end(Hud *h);

int hud_text_width(const char *s, int scale);
/* x,y is the top-left corner in pixels. */
void hud_text(Hud *h, const char *s, int x, int y, int scale, float r, float g, float b, float a);
void hud_text_shadow(Hud *h, const char *s, int x, int y, int scale, float r, float g, float b,
                     float a);
void hud_text_centered(Hud *h, const char *s, int cy, int scale, float r, float g, float b, float a);
void hud_rect(Hud *h, int x, int y, int w, int hh, float r, float g, float b, float a);
void hud_frame_rect(Hud *h, int x, int y, int w, int hh, int thickness, float r, float g, float b,
                    float a);
void hud_tile(Hud *h, int tile, int x, int y, int w, int hh, float a);
void hud_tile_sub(Hud *h, int tile, int tx, int ty, int tw, int th, int x, int y, int w, int hh,
                  float a);

#endif /* FOX_HUD_H */
