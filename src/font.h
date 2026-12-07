/* CuteCraft - bitmap font texture and text metrics. */
#ifndef FOX_FONT_H
#define FOX_FONT_H

#include <GLES2/gl2.h>

#define FONT_CELL_W 6 /* advance, in texels */
#define FONT_CELL_H 8

void atlas_font_upload(GLuint *out_texture);
void font_glyph_uv(char c, float *u0, float *v0, float *u1, float *v1);
int font_text_width(const char *s, int scale);

#endif /* FOX_FONT_H */
