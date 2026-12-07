#include "gl.h"
#include "util.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

GlContext glc;

static const char *egl_err_str(EGLint e) {
  switch (e) {
    case EGL_SUCCESS: return "success";
    case EGL_NOT_INITIALIZED: return "not initialized";
    case EGL_BAD_ACCESS: return "bad access";
    case EGL_BAD_ALLOC: return "bad alloc";
    case EGL_BAD_ATTRIBUTE: return "bad attribute";
    case EGL_BAD_CONFIG: return "bad config";
    case EGL_BAD_CONTEXT: return "bad context";
    case EGL_BAD_MATCH: return "bad match";
    case EGL_BAD_PARAMETER: return "bad parameter";
    case EGL_BAD_SURFACE: return "bad surface";
    default: return "unknown";
  }
}

static bool egl_pick_config(EGLDisplay dpy, EGLint surface_type, EGLConfig *out) {
  static const EGLint depth_try[] = {24, 16, 0};
  for (size_t i = 0; i < sizeof(depth_try) / sizeof(depth_try[0]); ++i) {
    EGLint attribs[] = {
        EGL_SURFACE_TYPE, surface_type,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, depth_try[i],
        EGL_STENCIL_SIZE, 0,
        EGL_NONE};
    EGLConfig cfgs[4];
    EGLint got = 0;
    if (!eglChooseConfig(dpy, attribs, cfgs, 4, &got) || got <= 0) continue;
    *out = cfgs[0];
    return true;
  }
  return false;
}

static bool egl_create_context(EGLDisplay dpy, EGLConfig config) {
  const EGLint ctx_attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
  glc.ctx = eglCreateContext(dpy, config, EGL_NO_CONTEXT, ctx_attribs);
  if (glc.ctx == EGL_NO_CONTEXT) {
    fox_log("eglCreateContext failed: %s", egl_err_str(eglGetError()));
    return false;
  }
  return true;
}

static bool init_headless(int width, int height) {
  glc.dpy = EGL_NO_DISPLAY;

  PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get_platform)
    glc.dpy = get_platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
  if (glc.dpy == EGL_NO_DISPLAY) glc.dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (glc.dpy == EGL_NO_DISPLAY) {
    fox_log("no EGL display available");
    return false;
  }

  EGLint version_major = 0, version_minor = 0;
  if (!eglInitialize(glc.dpy, &version_major, &version_minor)) {
    fox_log("eglInitialize failed: %s", egl_err_str(eglGetError()));
    return false;
  }
  fox_log("EGL %d.%d headless", version_major, version_minor);

  EGLConfig config;
  if (!egl_pick_config(glc.dpy, EGL_PBUFFER_BIT, &config)) {
    fox_log("no PBUFFER EGL config: %s", egl_err_str(eglGetError()));
    return false;
  }
  const EGLint pb_attribs[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
  glc.surf = eglCreatePbufferSurface(glc.dpy, config, pb_attribs);
  if (glc.surf == EGL_NO_SURFACE) {
    fox_log("pbuffer creation failed: %s", egl_err_str(eglGetError()));
    return false;
  }
  if (!egl_create_context(glc.dpy, config)) return false;
  if (!eglMakeCurrent(glc.dpy, glc.surf, glc.surf, glc.ctx)) {
    fox_log("eglMakeCurrent failed: %s", egl_err_str(eglGetError()));
    return false;
  }
  return true;
}

static bool init_windowed(int width, int height, const char *title, bool fullscreen) {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    fox_log("SDL_Init(video) failed: %s (SDL_VIDEODRIVER=%s)", SDL_GetError(),
            SDL_getenv("SDL_VIDEODRIVER") ? SDL_getenv("SDL_VIDEODRIVER") : "unset");
    return false;
  }
  fox_log("video driver: %s", SDL_GetCurrentVideoDriver());
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

  Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN;
  if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
  SDL_Window *win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                     width, height, flags);
  if (!win) {
    fox_log("SDL_CreateWindow failed: %s", SDL_GetError());
    return false;
  }

  /* Ask for ES 2 by name. Left unset, SDL hands the request to EGL with no version at
   * all, and the Mali blob on the R36S answers with a 1.x context - which has no
   * shaders, so every draw call in this engine would fail with an unhelpful code.
   * If a driver refuses the explicit request, fall back to asking for nothing. */
  SDL_GLContext ctx = EGL_NO_CONTEXT;
  for (int attempt = 0; attempt < 2 && ctx == EGL_NO_CONTEXT; ++attempt) {
    if (attempt == 0) {
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    } else {
      fox_log("no ES 2 context (%s), asking EGL without a version", SDL_GetError());
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 0);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    }
    ctx = SDL_GL_CreateContext(win);
  }
  if (!ctx) {
    fox_log("SDL_GL_CreateContext failed: %s", SDL_GetError());
    SDL_DestroyWindow(win);
    return false;
  }
  glc.sdl_window = win;
  glc.ctx = (EGLContext)ctx;
  glc.dpy = eglGetCurrentDisplay();
  glc.surf = eglGetCurrentSurface(EGL_DRAW);
  SDL_GetWindowSize(win, &width, &height);
  glc.width = width;
  glc.height = height;
  return true;
}

bool gl_init(int width, int height, const char *title, bool fullscreen, bool headless) {
  memset(&glc, 0, sizeof(glc));
  glc.headless = headless;
  bool ok = headless ? init_headless(width, height) : init_windowed(width, height, title, fullscreen);
  if (!ok) return false;

  glc.width = width;
  glc.height = height;
  if (headless) {
    EGLint sw = 0, sh = 0;
    eglQuerySurface(glc.dpy, glc.surf, EGL_WIDTH, &sw);
    eglQuerySurface(glc.dpy, glc.surf, EGL_HEIGHT, &sh);
    if (sw > 0 && sh > 0) { glc.width = sw; glc.height = sh; }
  }
  glViewport(0, 0, glc.width, glc.height);
  fox_log("GL renderer: %s | vendor: %s | version: %s",
          (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VENDOR),
          (const char *)glGetString(GL_VERSION));
  return true;
}

void gl_shutdown(void) {
  if (glc.sdl_window) {
    SDL_GL_DeleteContext((SDL_GLContext)glc.ctx);
    SDL_DestroyWindow((SDL_Window *)glc.sdl_window);
    glc.sdl_window = NULL;
  } else if (glc.dpy != EGL_NO_DISPLAY) {
    eglMakeCurrent(glc.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (glc.ctx != EGL_NO_CONTEXT) eglDestroyContext(glc.dpy, glc.ctx);
    if (glc.surf != EGL_NO_SURFACE) eglDestroySurface(glc.dpy, glc.surf);
    eglTerminate(glc.dpy);
  }
  glc.ctx = EGL_NO_CONTEXT;
  glc.surf = EGL_NO_SURFACE;
  glc.dpy = EGL_NO_DISPLAY;
}

void gl_present(void) {
  if (glc.sdl_window) SDL_GL_SwapWindow((SDL_Window *)glc.sdl_window);
  else if (glc.dpy != EGL_NO_DISPLAY) eglSwapBuffers(glc.dpy, glc.surf);
}

void gl_set_swap_interval(int interval) {
  if (glc.sdl_window) SDL_GL_SetSwapInterval(interval);
  else if (glc.dpy != EGL_NO_DISPLAY) eglSwapInterval(glc.dpy, interval);
}

GLuint gl_build_program(const char *vsrc, const char *fsrc, char *err, int errlen) {
  GLuint vs = glCreateShader(GL_VERTEX_SHADER);
  glShaderSource(vs, 1, &vsrc, NULL);
  glCompileShader(vs);
  GLint ok = GL_FALSE;
  glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    GLint len = 0;
    glGetShaderiv(vs, GL_INFO_LOG_LENGTH, &len);
    if (len > 0 && err && errlen > 0) {
      GLsizei got = 0;
      glGetShaderInfoLog(vs, errlen - 1, &got, err);
      err[errlen - 1] = '\0';
    }
    fox_log("vertex shader failed:\n%s", err && err[0] ? err : "(no log)");
    glDeleteShader(vs);
    return 0;
  }
  GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
  glShaderSource(fs, 1, &fsrc, NULL);
  glCompileShader(fs);
  glGetShaderiv(fs, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    GLint len = 0;
    glGetShaderiv(fs, GL_INFO_LOG_LENGTH, &len);
    if (len > 0 && err && errlen > 0) {
      GLsizei got = 0;
      glGetShaderInfoLog(fs, errlen - 1, &got, err);
      err[errlen - 1] = '\0';
    }
    fox_log("fragment shader failed:\n%s", err && err[0] ? err : "(no log)");
    glDeleteShader(vs);
    glDeleteShader(fs);
    return 0;
  }
  GLuint prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
  glLinkProgram(prog);
  glDeleteShader(vs);
  glDeleteShader(fs);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  if (!ok) {
    GLint len = 0;
    glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
    if (len > 0 && err && errlen > 0) {
      GLsizei got = 0;
      glGetProgramInfoLog(prog, errlen - 1, &got, err);
      err[errlen - 1] = '\0';
    }
    fox_log("link failed:\n%s", err && err[0] ? err : "(no log)");
    glDeleteProgram(prog);
    return 0;
  }
  return prog;
}

GLint gl_loc(GLuint program, const char *name) { return glGetUniformLocation(program, name); }

GLint gl_attr(GLuint program, const char *name) { return glGetAttribLocation(program, name); }

bool gl_save_ppm(const char *path) {
  int w = glc.width, h = glc.height;
  size_t row = (size_t)w * 4;
  unsigned char *buf = (unsigned char *)malloc(row * (size_t)h);
  if (!buf) return false;
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf);
  if (glGetError() != GL_NO_ERROR) {
    free(buf);
    fox_log("glReadPixels failed for %s", path);
    return false;
  }
  FILE *f = fopen(path, "wb");
  if (!f) {
    free(buf);
    return false;
  }
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  unsigned char *line = (unsigned char *)malloc((size_t)w * 3);
  if (!line) { fclose(f); free(buf); return false; }
  for (int y = h - 1; y >= 0; --y) { /* GL is bottom-up, PPM is top-down */
    const unsigned char *src = buf + (size_t)y * row;
    for (int x = 0; x < w; ++x) {
      line[x * 3 + 0] = src[x * 4 + 0];
      line[x * 3 + 1] = src[x * 4 + 1];
      line[x * 3 + 2] = src[x * 4 + 2];
    }
    fwrite(line, 1, (size_t)w * 3, f);
  }
  free(line);
  fclose(f);
  free(buf);
  fox_log("wrote %s (%dx%d)", path, w, h);
  return true;
}

const char *gl_vendor_string(void) { return (const char *)glGetString(GL_VENDOR); }
