/* CuteCraft - 5x7 bitmap font, painted into one small texture at boot.
 * UI text is drawn in upper case; lowercase letters reuse the same cells.
 */
#include "atlas.h"
#include "util.h"

#include <string.h>

#define FONT_PX_W 128
#define FONT_PX_H 64
#define CELL_W 8
#define CELL_H 8
#define COLS 16

typedef struct {
  char ch;
  uint8_t rows[7]; /* bit 4 = leftmost pixel */
} Glyph;

#define B(...) __VA_ARGS__

static const Glyph k_glyphs[] = {
    {' ', B({0, 0, 0, 0, 0, 0, 0})},
    {'!', B({4, 4, 4, 4, 4, 0, 4})},
    {'"', B({10, 10, 0, 0, 0, 0, 0})},
    {'#', B({10, 10, 31, 10, 31, 10, 10})},
    {'%', B({25, 26, 2, 4, 8, 22, 19})},
    {'&', B({12, 18, 20, 8, 21, 18, 13})},
    {'\'', B({4, 4, 0, 0, 0, 0, 0})},
    {'(', B({2, 4, 8, 8, 8, 4, 2})},
    {')', B({8, 4, 2, 2, 2, 4, 8})},
    {'*', B({0, 4, 21, 14, 21, 4, 0})},
    {'+', B({0, 4, 4, 31, 4, 4, 0})},
    {',', B({0, 0, 0, 0, 12, 4, 8})},
    {'-', B({0, 0, 0, 31, 0, 0, 0})},
    {'.', B({0, 0, 0, 0, 0, 12, 12})},
    {'/', B({1, 2, 2, 4, 8, 8, 16})},
    {'0', B({14, 17, 19, 21, 25, 17, 14})},
    {'1', B({4, 12, 4, 4, 4, 4, 12})},
    {'2', B({14, 17, 1, 2, 4, 8, 31})},
    {'3', B({31, 2, 4, 2, 1, 17, 14})},
    {'4', B({2, 6, 10, 18, 31, 2, 2})},
    {'5', B({31, 16, 30, 1, 1, 17, 14})},
    {'6', B({6, 8, 16, 30, 17, 17, 14})},
    {'7', B({31, 1, 2, 4, 8, 8, 8})},
    {'8', B({14, 17, 17, 14, 17, 17, 14})},
    {'9', B({14, 17, 17, 15, 1, 2, 12})},
    {':', B({0, 0, 12, 0, 0, 12, 0})},
    {';', B({0, 0, 12, 0, 12, 4, 8})},
    {'<', B({2, 4, 8, 16, 8, 4, 2})},
    {'=', B({0, 0, 31, 0, 31, 0, 0})},
    {'>', B({8, 4, 2, 1, 2, 4, 8})},
    {'?', B({14, 17, 1, 2, 4, 0, 4})},
    {'@', B({14, 17, 23, 21, 23, 16, 14})},
    {'A', B({14, 17, 17, 31, 17, 17, 17})},
    {'B', B({30, 17, 17, 30, 17, 17, 30})},
    {'C', B({14, 17, 16, 16, 16, 17, 14})},
    {'D', B({30, 17, 17, 17, 17, 17, 30})},
    {'E', B({31, 16, 16, 30, 16, 16, 31})},
    {'F', B({31, 16, 16, 30, 16, 16, 16})},
    {'G', B({14, 17, 16, 23, 17, 17, 15})},
    {'H', B({17, 17, 17, 31, 17, 17, 17})},
    {'I', B({31, 4, 4, 4, 4, 4, 31})},
    {'J', B({7, 2, 2, 2, 2, 18, 12})},
    {'K', B({17, 18, 20, 24, 20, 18, 17})},
    {'L', B({16, 16, 16, 16, 16, 16, 31})},
    {'M', B({17, 27, 21, 21, 17, 17, 17})},
    {'N', B({17, 25, 21, 19, 17, 17, 17})},
    {'O', B({14, 17, 17, 17, 17, 17, 14})},
    {'P', B({30, 17, 17, 30, 16, 16, 16})},
    {'Q', B({14, 17, 17, 17, 21, 18, 13})},
    {'R', B({30, 17, 17, 30, 20, 18, 17})},
    {'S', B({15, 16, 16, 14, 1, 1, 30})},
    {'T', B({31, 4, 4, 4, 4, 4, 4})},
    {'U', B({17, 17, 17, 17, 17, 17, 14})},
    {'V', B({17, 17, 17, 17, 17, 10, 4})},
    {'W', B({17, 17, 17, 21, 21, 27, 17})},
    {'X', B({17, 17, 10, 4, 10, 17, 17})},
    {'Y', B({17, 17, 10, 4, 4, 4, 4})},
    {'Z', B({31, 1, 2, 4, 8, 16, 31})},
    {'[', B({14, 8, 8, 8, 8, 8, 14})},
    {'\\', B({16, 8, 8, 4, 2, 2, 1})},
    {']', B({14, 2, 2, 2, 2, 2, 14})},
    {'^', B({4, 10, 17, 0, 0, 0, 0})},
    {'_', B({0, 0, 0, 0, 0, 0, 31})},
    {'`', B({8, 4, 0, 0, 0, 0, 0})},
    {'{', B({3, 4, 4, 8, 4, 4, 3})},
    {'|', B({4, 4, 4, 4, 4, 4, 4})},
    {'}', B({24, 4, 4, 2, 4, 4, 24})},
    {'~', B({0, 0, 9, 22, 0, 0, 0})},
};

static const uint8_t *glyph_rows(char c) {
  if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  for (size_t i = 0; i < sizeof(k_glyphs) / sizeof(k_glyphs[0]); ++i)
    if (k_glyphs[i].ch == c) return k_glyphs[i].rows;
  return NULL;
}

void atlas_font_upload(GLuint *out) {
  static uint8_t img[FONT_PX_W * FONT_PX_H * 4];
  memset(img, 0, sizeof(img));

  for (int c = 32; c < 127; ++c) {
    int idx = c - 32;
    int ox = (idx % COLS) * CELL_W;
    int oy = (idx / COLS) * CELL_H;
    const uint8_t *rows = glyph_rows((char)c);
    if (!rows) {
      /* unknown codepoint: hollow box so it is visible, not blank */
      for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 5; ++x) {
          if (y == 0 || y == 6 || x == 0 || x == 4) {
            uint8_t *p = img + ((size_t)(oy + y) * FONT_PX_W + (ox + x)) * 4;
            p[0] = p[1] = p[2] = 255;
            p[3] = 255;
          }
        }
      continue;
    }
    for (int y = 0; y < 7; ++y)
      for (int x = 0; x < 5; ++x) {
        if (!(rows[y] & (1 << (4 - x)))) continue;
        uint8_t *p = img + ((size_t)(oy + y) * FONT_PX_W + (ox + x)) * 4;
        p[0] = p[1] = p[2] = 255;
        p[3] = 255;
      }
  }

  glGenTextures(1, out);
  glBindTexture(GL_TEXTURE_2D, *out);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, FONT_PX_W, FONT_PX_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void font_glyph_uv(char c, float *u0, float *v0, float *u1, float *v1) {
  if (c < 32 || c >= 127) c = '?';
  int idx = c - 32;
  float su = 1.0f / (float)FONT_PX_W, sv = 1.0f / (float)FONT_PX_H;
  float x = (float)(idx % COLS) * CELL_W, y = (float)(idx / COLS) * CELL_H;
  *u0 = x * su;
  *v0 = y * sv;
  *u1 = (x + 5.0f) * su;
  *v1 = (y + 7.0f) * sv;
}

int font_text_width(const char *s, int scale) {
  int n = 0;
  for (const char *p = s; *p; ++p) n++;
  return n * 6 * scale;
}
