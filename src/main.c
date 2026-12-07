/* Foxcraft - entry point: options, main loop, frame pacing. */

#include "cfg.h"
#include "game.h"
#include "gl.h"
#include "input.h"
#include "util.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
  int width, height;
  bool fullscreen;
  bool headless;
  int frames;            /* 0 = run until quit */
  char shot[512];        /* capture at the final frame */
  uint32_t seed;
  bool seed_set;
  WorldPreset preset;
  bool preset_set;
  bool write_config;
  bool verbose;
  float cam_yaw, cam_pitch, cam_rise;
  bool cam_set;
} Options;

static void usage(const char *argv0) {
  printf("Usage: %s [options]\n"
         "  --width N --height N   window size (default 640x480, the R36S panel)\n"
         "  --fullscreen           borderless fullscreen\n"
         "  --headless             EGL pbuffer, no window (automated checks)\n"
         "  --frames N             exit after N frames\n"
         "  --screenshot PATH      write a PPM of the last rendered frame\n"
         "  --world small|medium|large\n"
         "  --seed N\n"
         "  --cam yaw,pitch,rise   override the starting view (degrees, blocks)\n"
         "  --savedir DIR          config, saves and screenshots (default: current directory)\n"
         "  --make-config          write a documented foxcraft.cfg and exit\n"
         "  --verbose\n",
         argv0);
}

static bool parse_args(int argc, char **argv, Options *o) {
  o->width = 640;
  o->height = 480;
  o->fullscreen = false;
  o->headless = false;
  o->frames = 0;
  o->shot[0] = '\0';
  o->seed = 0;
  o->seed_set = false;
  o->preset = WP_MEDIUM;
  o->preset_set = false;
  o->write_config = false;
  o->verbose = false;
  o->cam_yaw = 0.0f;
  o->cam_pitch = 0.0f;
  o->cam_rise = 0.0f;
  o->cam_set = false;

  for (int i = 1; i < argc; ++i) {
    const char *a = argv[i];
    const char *nxt = (i + 1 < argc) ? argv[i + 1] : NULL;
    if (!strcmp(a, "--width") && nxt) o->width = atoi(nxt), i++;
    else if (!strcmp(a, "--height") && nxt) o->height = atoi(nxt), i++;
    else if (!strcmp(a, "--fullscreen")) o->fullscreen = true;
    else if (!strcmp(a, "--headless")) o->headless = true;
    else if (!strcmp(a, "--frames") && nxt) o->frames = atoi(nxt), i++;
    else if (!strcmp(a, "--screenshot") && nxt) snprintf(o->shot, sizeof(o->shot), "%s", nxt), i++;
    else if (!strcmp(a, "--world") && nxt) o->preset = world_preset_by_name(nxt, WP_MEDIUM), o->preset_set = true, i++;
    else if (!strcmp(a, "--seed") && nxt) o->seed = (uint32_t)strtoul(nxt, NULL, 10), o->seed_set = true, i++;
    else if (!strcmp(a, "--savedir") && nxt) cfg_set_data_dir(nxt), i++;
    else if (!strcmp(a, "--cam") && nxt) {
      float y, p, r;
      if (sscanf(nxt, "%f,%f,%f", &y, &p, &r) == 3) {
        o->cam_yaw = y * 0.0174532924f;
        o->cam_pitch = p * 0.0174532924f;
        o->cam_rise = r;
        o->cam_set = true;
      }
      i++;
    } else if (!strcmp(a, "--make-config")) o->write_config = true;
    else if (!strcmp(a, "--verbose")) o->verbose = true;
    else if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(argv[0]); return false; }
    else { fprintf(stderr, "unknown option: %s\n", a); usage(argv[0]); return false; }
  }
  if (o->width < 160 || o->height < 120) { fprintf(stderr, "window too small\n"); return false; }
  return true;
}

int main(int argc, char **argv) {
  Options opt;
  if (!parse_args(argc, argv, &opt)) return opt.verbose ? 0 : 1;
  fox_log_set_verbose(opt.verbose);

  cfg_defaults(&cfg);
  char cfgpath[600];
  snprintf(cfgpath, sizeof(cfgpath), "%s/foxcraft.cfg", cfg_data_dir());
  if (opt.write_config) {
    bool ok = cfg_write_template(cfgpath);
    printf("%s %s\n", ok ? "wrote" : "failed to write", cfgpath);
    return ok ? 0 : 1;
  }
  cfg_load(&cfg, cfgpath);
  if (opt.preset_set) cfg.preset = opt.preset;
  if (opt.seed_set) cfg.seed = opt.seed;

  fox_log("%s %s starting (world: %s, seed %u)", FOX_NAME, FOX_VERSION,
          world_spec(cfg.preset)->name, cfg.seed);

  if (!gl_init(opt.width, opt.height, FOX_NAME, opt.fullscreen, opt.headless)) {
    fprintf(stderr, "could not create an OpenGL ES 2.0 context\n");
    return 1;
  }
  gl_set_swap_interval(opt.headless ? 0 : 1);
  {
    GLint depth_bits = -1, stencil_bits = -1, r_bits = -1;
    glGetIntegerv(GL_DEPTH_BITS, &depth_bits);
    glGetIntegerv(GL_STENCIL_BITS, &stencil_bits);
    glGetIntegerv(GL_RED_BITS, &r_bits);
    fox_log("framebuffer: r=%d depth=%d stencil=%d glerr=%x", (int)r_bits, (int)depth_bits,
            (int)stencil_bits, (unsigned)glGetError());
  }

  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  glEnable(GL_CULL_FACE);
  glCullFace(GL_BACK);
  glViewport(0, 0, glc.width, glc.height);

  Game game;
  if (!game_init(&game, cfg.preset, cfg.seed)) {
    gl_shutdown();
    return 1;
  }
  game.screen_w = glc.width;
  game.screen_h = glc.height;

  if (opt.cam_set || opt.headless) {
    if (!opt.cam_set) {
      opt.cam_yaw = 0.85f;
      opt.cam_pitch = -0.16f;
      opt.cam_rise = 7.0f;
    }
    game.player.pos.y += opt.cam_rise;
    game.player.vel = v3(0, 0, 0);
    game.player.yaw = opt.cam_yaw;
    game.player.pitch = opt.cam_pitch;
    game.player.flying = true;
  }

  input_init();
  if (!opt.headless && !input_has_controller()) input_set_mouse_capture(true);

  const float step = 1.0f / 60.0f;
  double acc = 0.0;
  Uint32 start = SDL_GetTicks();
  Uint64 t_last = SDL_GetPerformanceCounter();
  int frame = 0;
  float fps_acc = 0.0f;
  int fps_n = 0;
  bool running = true;

  while (running) {
    Uint64 now = SDL_GetPerformanceCounter();
    float dt = (float)((double)(now - t_last) / (double)SDL_GetPerformanceFrequency());
    t_last = now;
    if (dt > 0.25f) dt = 0.25f;
    if (opt.headless && dt < 1.0f / 60.0f) dt = 1.0f / 60.0f; /* headless frames cost no
                                                     * vsync wait, so keep the sim clock
                                                     * moving or nothing ever animates */
    if (dt <= 0.0f) dt = 0.001f;

    input_new_frame(dt);
    Intent in;
    memset(&in, 0, sizeof(in));
    in.hotbar_pick = -1;
    if (!input_pump(&in)) running = false;
    if (in.quit) running = false;

    acc += dt;
    int steps = 0;
    while (acc >= (double)step && steps < 4) {
      game_frame(&game, &in, step);
      acc -= step;
      steps++;
      memset(in.press, 0, sizeof(in.press)); /* button edges belong to one step */
      in.hotbar_pick = -1;
    }

    if (game.want_quit) running = false;

    /* how far into the next step the render sits, for creature smoothing */
    game.sim_alpha = fox_clampf((float)(acc / (double)step), 0.0f, 1.0f);

    game_draw(&game);

    fps_acc += dt;
    fps_n++;
    if (fps_acc >= 0.5f) {
      game.fps = (int)((float)fps_n / fps_acc + 0.5f);
      fps_acc = 0.0f;
      fps_n = 0;
    }

    /* capture the frame we just drew, while it is still the read buffer */
    if (opt.shot[0] && opt.frames > 0 && frame + 1 >= opt.frames && !gl_save_ppm(opt.shot))
      fprintf(stderr, "screenshot failed\n");

    gl_present();
    frame++;
    if (opt.frames > 0 && frame >= opt.frames) running = false;

    if (!opt.headless && cfg.fps_cap > 0) {
      Uint32 elapsed = SDL_GetTicks() - start;
      Uint32 want = (Uint32)((double)frame * (1000.0 / (double)cfg.fps_cap));
      if (want > elapsed) SDL_Delay(want - elapsed);
    }
  }

  double secs = (double)(SDL_GetTicks() - start) / 1000.0;
  if (secs > 0.0) fox_log("%d frames in %.2fs = %.1f fps", frame, secs, (double)frame / secs);

  input_shutdown();
  game_free(&game);
  gl_shutdown();
  return 0;
}
