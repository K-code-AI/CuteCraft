#include "input.h"
#include "util.h"

#include <math.h>
#include <string.h>

static SDL_GameController *g_pad = NULL;
static bool g_capture = false;

/* Last frame's cursor input, so menus get edges rather than a held direction. */
static bool g_nav_up, g_nav_down, g_nav_left, g_nav_right;

static void open_first_pad(void) {
  if (g_pad) return;
  int n = SDL_NumJoysticks();
  for (int i = 0; i < n; ++i) {
    if (!SDL_IsGameController(i)) continue;
    g_pad = SDL_GameControllerOpen(i);
    if (g_pad) {
      fox_log("gamepad: %s", SDL_GameControllerName(g_pad));
      break;
    }
  }
  if (!g_pad) fox_log("gamepad: none found, using keyboard");
}

void input_init(void) {
  open_first_pad();
}

void input_shutdown(void) {
  if (g_pad) SDL_GameControllerClose(g_pad);
  g_pad = NULL;
}

bool input_has_controller(void) { return g_pad != NULL; }

void input_set_mouse_capture(bool on) {
  g_capture = on;
  SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
}

void input_new_frame(float dt) {
  (void)dt;
}

static void press_action(Intent *in, Action a, bool down) {
  if (a < 0 || a >= ACT_COUNT) return;
  if (down && !in->act[a]) in->press[a] = true;
  in->act[a] = down;
}

static bool key_down(int key) {
  if (!key) return false;
  SDL_Scancode sc = SDL_GetScancodeFromKey((SDL_Keycode)key);
  if (sc == SDL_SCANCODE_UNKNOWN) return false;
  int n = 0;
  const Uint8 *st = SDL_GetKeyboardState(&n);
  return st && (int)sc >= 0 && (int)sc < n && st[sc] != 0;
}

bool input_pump(Intent *in) {
  memset(in, 0, sizeof(*in));
  in->hotbar_pick = -1;
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    switch (e.type) {
      case SDL_QUIT:
        in->quit = true;
        break;
      case SDL_APP_TERMINATING:
        in->quit = true;
        break;
      case SDL_CONTROLLERDEVICEADDED:
        open_first_pad();
        break;
      case SDL_KEYDOWN:
        if (e.key.repeat) break;
        if (e.key.keysym.sym == SDLK_TAB) {
          input_set_mouse_capture(!g_capture);
          break;
        }
        if (e.key.keysym.sym >= SDLK_1 && e.key.keysym.sym <= SDLK_9) {
          in->hotbar_pick = e.key.keysym.sym - SDLK_1;
        } else if (e.key.keysym.sym == SDLK_0) {
          in->hotbar_pick = 9;
        } else if (e.key.keysym.sym == SDLK_MINUS) {
          in->hotbar_pick = 10;
        } else if (e.key.keysym.sym == SDLK_EQUALS) {
          in->hotbar_pick = 11;
        }
        for (int a = 0; a < ACT_COUNT; ++a) {
          const Bind *b = &cfg.binds[a];
          if ((b->key && b->key == e.key.keysym.sym) || (b->key2 && b->key2 == e.key.keysym.sym))
            press_action(in, (Action)a, true);
        }
        break;
      case SDL_KEYUP:
        for (int a = 0; a < ACT_COUNT; ++a) {
          const Bind *b = &cfg.binds[a];
          bool was = (b->key && b->key == e.key.keysym.sym) || (b->key2 && b->key2 == e.key.keysym.sym);
          if (was) {
            /* recompute from keyboard state so two keys on one action behave */
            bool still = key_down(b->key) || key_down(b->key2);
            press_action(in, (Action)a, still);
          }
        }
        break;
      case SDL_CONTROLLERBUTTONDOWN:
        for (int a = 0; a < ACT_COUNT; ++a) {
          const Bind *b = &cfg.binds[a];
          if (b->btn == e.cbutton.button || b->btn2 == e.cbutton.button)
            press_action(in, (Action)a, true);
        }
        break;
      case SDL_CONTROLLERBUTTONUP:
        for (int a = 0; a < ACT_COUNT; ++a) {
          const Bind *b = &cfg.binds[a];
          if (b->btn == e.cbutton.button || b->btn2 == e.cbutton.button) {
            bool still = false;
            if (g_pad) {
              if (b->btn >= 0 && SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)b->btn))
                still = true;
              if (b->btn2 >= 0 && SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)b->btn2))
                still = true;
            }
            still = still || key_down(b->key) || key_down(b->key2);
            press_action(in, (Action)a, still);
          }
        }
        break;
      case SDL_MOUSEBUTTONDOWN:
        if (!g_capture && e.button.button == SDL_BUTTON_LEFT) input_set_mouse_capture(true);
        if (e.button.button == SDL_BUTTON_LEFT) press_action(in, ACT_BREAK, true);
        if (e.button.button == SDL_BUTTON_RIGHT) press_action(in, ACT_PLACE, true);
        break;
      case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT) press_action(in, ACT_BREAK, key_down(SDLK_LSHIFT));
        if (e.button.button == SDL_BUTTON_RIGHT) press_action(in, ACT_PLACE, false);
        break;
      case SDL_MOUSEWHEEL:
        if (e.wheel.y > 0) in->hotbar_pick = -2; /* handled below as "previous" */
        else if (e.wheel.y < 0) in->hotbar_pick = -3;
        break;
      default:
        break;
    }
  }

  /* --- held keyboard buttons (movement is sampled, not event driven) --- */
  for (int a = 0; a < ACT_COUNT; ++a) {
    const Bind *b = &cfg.binds[a];
    bool down = key_down(b->key) || key_down(b->key2);
    if (g_pad) {
      if (b->btn >= 0 && SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)b->btn))
        down = true;
      if (b->btn2 >= 0 && SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)b->btn2))
        down = true;
    }
    press_action(in, (Action)a, down);
  }

  /* --- analog --- */
  float mx = 0.0f, mz = 0.0f, lx = 0.0f, ly = 0.0f;
  float a0 = 0.0f, a1 = 0.0f; /* left stick for the menu cursor */
  if (g_pad) {
    a0 = (float)SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
    a1 = (float)SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
    float a2 = (float)SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
    float a3 = (float)SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
    if (cfg.swap_sticks) {
      float t0 = a0, t1 = a1;
      a0 = a2; a1 = a3; a2 = t0; a3 = t1;
    }
    float dm = cfg.deadzone_move, dl = cfg.deadzone_look;
    if (fabsf(a0) > dm) mx += a0;
    if (fabsf(a1) > dm) mz += -a1;
    if (fabsf(a2) > dl) lx += a2;
    if (fabsf(a3) > dl) ly += -a3;
    if (cfg.invert_y) ly = -ly;
    if (cfg.invert_x) lx = -lx;
    if (cfg.dpad_look) {
      if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) lx -= 1.0f;
      if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) lx += 1.0f;
      if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) ly += 1.0f;
      if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) ly -= 1.0f;
    }
  }

  /* Keyboard movement. The pad feeds an analog stick, keys feed the same axes at full
     deflection so walking feels identical apart from having no gradient. */
  if (key_down('w') || key_down(SDLK_UP)) mz += 1.0f;
  if (key_down('s') || key_down(SDLK_DOWN)) mz -= 1.0f;
  if (key_down('d') || key_down(SDLK_RIGHT)) mx += 1.0f;
  if (key_down('a') || key_down(SDLK_LEFT)) mx -= 1.0f;

  if (g_capture) {
    int mdx = 0, mdy = 0;
    SDL_GetRelativeMouseState(&mdx, &mdy);
    float ms = cfg.look_sens_x / 260.0f;
    lx += (float)mdx * ms;
    ly += (float)mdy * ms * (cfg.invert_y ? -1.0f : 1.0f);
  }

  in->move_x = fox_clampf(mx, -1.0f, 1.0f);
  in->move_z = fox_clampf(mz, -1.0f, 1.0f);
  in->look_x = lx * cfg.look_sens_x * in->dt;
  in->look_y = ly * cfg.look_sens_y * in->dt;

  /* --- menu cursor: dpad or left stick on the pad, arrows and W/S on keys --- */
  bool nu = false, nd = false, nl = false, nr = false;
  if (g_pad) {
    if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) nu = true;
    if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) nd = true;
    if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) nl = true;
    if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) nr = true;
    if (a0 <= -0.6f) nl = true;
    if (a0 >= 0.6f) nr = true;
    if (a1 >= 0.6f) nu = true; /* a1 is un-inverted left stick Y, up is positive */
    if (a1 <= -0.6f) nd = true;
  }
  if (key_down(SDLK_UP) || key_down('w')) nu = true;
  if (key_down(SDLK_DOWN) || key_down('s')) nd = true;
  if (key_down(SDLK_LEFT)) nl = true;
  if (key_down(SDLK_RIGHT)) nr = true;
  in->nav_up = nu && !g_nav_up;
  in->nav_down = nd && !g_nav_down;
  in->nav_left = nl && !g_nav_left;
  in->nav_right = nr && !g_nav_right;
  g_nav_up = nu;
  g_nav_down = nd;
  g_nav_left = nl;
  g_nav_right = nr;

  if (in->hotbar_pick == -2) {
    in->press[ACT_PREV] = true;
    in->hotbar_pick = -1;
  } else if (in->hotbar_pick == -3) {
    in->press[ACT_NEXT] = true;
    in->hotbar_pick = -1;
  }
  return !in->quit;
}
