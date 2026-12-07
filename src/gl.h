/* CuteCraft - EGL / OpenGL ES 2.0 context and tiny shader helpers.
 *
 * Two creation paths on purpose:
 *   windowed  - SDL2 owns the native window (the R36S and desktop case)
 *   headless  - EGL pbuffer on a surfaceless display, for automated checks
 */
#ifndef FOX_GL_H
#define FOX_GL_H

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdbool.h>

typedef struct {
  void *sdl_window; /* SDL_Window *, NULL when headless */
  EGLDisplay dpy;
  EGLSurface surf;
  EGLContext ctx;
  int width, height;
  bool headless;
} GlContext;

extern GlContext glc;

bool gl_init(int width, int height, const char *title, bool fullscreen, bool headless);
void gl_shutdown(void);
void gl_present(void);
void gl_set_swap_interval(int interval);

GLuint gl_build_program(const char *vsrc, const char *fsrc, char *err, int errlen);
GLint gl_loc(GLuint program, const char *name);  /* uniform location  */
GLint gl_attr(GLuint program, const char *name); /* attribute location */

/* Dump the current back buffer to a binary PPM. Used by the automated checks. */
bool gl_save_ppm(const char *path);

const char *gl_vendor_string(void);

#endif /* FOX_GL_H */
