/* Two ways to reach a gamepad.
 *
 * SDL's game controller layer only opens a pad it has a mapping for, and a mapping
 * is a vendor/product line in a database. EmuELEC keeps one at
 * /usr/config/SDL-GameControllerDB/gamecontrollerdb.txt and PortMaster ships
 * another; neither is loaded by SDL on its own. Until a line matches, an ordinary
 * pad - an 8BitDo on a desktop, the R36S play_joystick - is simply invisible here.
 * So: load whatever database we can find, and if the device is still unmapped talk
 * to it raw through the plain Linux button and axis order. */

#include "input.h"
#include "util.h"

#include <math.h>
#include <string.h>

static SDL_GameController *g_pad = NULL;
static SDL_Joystick *g_raw = NULL;
static int g_raw_axes, g_raw_buttons, g_raw_hats;

static bool g_capture = false;
static float g_dt = 1.0f / 60.0f;
static float g_pad_retry = 2.0f;

/* Intent is rebuilt from scratch every frame, so "was it already down" cannot be
 * read off it. It has to be remembered here: asking the fresh Intent was what made
 * one press of a held key look like sixty. */
static bool g_held[ACT_COUNT];

/* Last frame's cursor input, so menus get edges rather than a held direction. */
static bool g_nav_up, g_nav_down, g_nav_left, g_nav_right;

/* Last frame's held state for the logical pad buttons, so the Settings page can
 * capture "the button just pressed" the same way for mapped and raw pads. */
static bool g_btn_held[15];

/* Last frame's held state for the two triggers, so the inventory gets a clean
 * L2 / R2 press edge rather than a held axis. */
static bool g_trig_l_held, g_trig_r_held;
static bool g_tab_key_l, g_tab_key_r;

/* logical SDL_GameControllerButton -> button number on a plain evdev pad, which is
 * the order the kernel hands out: A B X Y, LB RB LT RT, Back Start L3 R3, dpad. */
static const int k_raw_btn[15] = {
    /*  A  */ 0,     /*  B  */ 1, /*  X  */ 2,     /*  Y  */ 3,
    /* BACK*/ 8,     /*GUIDE*/ -1,/* START*/ 9,    /* L3  */ 10,
    /* R3  */ 11,    /*  LB */ 4, /*  RB */ 5,     /* UP  */ 12,
    /* DOWN*/ 13,    /* LEFT*/ 14,/* RIGHT*/ 15};

/* Some handhelds number their face buttons against the labels printed on the shell.
 * The R36S reports as play_joystick and its kernel sends the button labelled Y as
 * number 2 and the one labelled X as number 3 - the reverse of the table above.
 * When such a pad is opened the two face entries trade places, so logical X and Y
 * mean the buttons the player can see labelled X and Y. Mapped pads are left
 * alone: there the database line is the authority. */
static bool g_face_swap = false;

/* The device build (FOX_DEVICE, passed by tools/build-device.sh) targets the R36S,
 * which has no physical keyboard of its own. Its kernel mirrors some face buttons
 * onto the keyboard as real key events, and those echoes once leaked past the pad
 * dormancy gate below in frames where the polled pad state did not yet show the
 * button - pressing X then fired both the pad action and the key bound to 'x',
 * which quits the game. The only text input on the device is the on-screen
 * keyboard, and that is driven by pad actions, not by keys, so there every
 * keyboard path is compiled out and the pad is the only hand input. Desktop
 * builds keep the keyboard exactly as it was. */
#if defined(FOX_DEVICE)
#define KEYBOARD_ON 0
#else
#define KEYBOARD_ON 1
#endif

static int load_controller_db(void) {
  char beside[512];
  int n = 0;
  const char *try_paths[4];
  const char *base = SDL_GetBasePath();
  if (base && snprintf(beside, sizeof(beside), "%sgamecontrollerdb.txt", base) > 0)
    try_paths[n++] = beside;
  try_paths[n++] = "gamecontrollerdb.txt";
  try_paths[n++] = "/usr/config/SDL-GameControllerDB/gamecontrollerdb.txt";
  try_paths[n++] = "/storage/roms/ports/PortMaster/gamecontrollerdb.txt";

  for (int i = 0; i < n; ++i) {
    int added = SDL_GameControllerAddMappingsFromFile(try_paths[i]);
    if (added > 0) {
      fox_log("gamepad: %d mappings from %s", added, try_paths[i]);
      return added;
    }
  }
  fox_log("gamepad: no controller database found, using the generic layout");
  return 0;
}

static void close_pad(void) {
  if (g_pad) SDL_GameControllerClose(g_pad);
  if (g_raw) SDL_JoystickClose(g_raw);
  g_pad = NULL;
  g_raw = NULL;
  g_raw_axes = g_raw_buttons = g_raw_hats = 0;
  g_face_swap = false;
}

static bool open_raw(int index) {
  g_raw = SDL_JoystickOpen(index);
  if (!g_raw) return false;
  g_raw_axes = SDL_JoystickNumAxes(g_raw);
  g_raw_buttons = SDL_JoystickNumButtons(g_raw);
  g_raw_hats = SDL_JoystickNumHats(g_raw);
  const char *name = SDL_JoystickName(g_raw);
  /* The R36S shell prints its face buttons in the opposite order to the numbers
   * its kernel reports; recognize it by name and trade the two face entries. */
  g_face_swap = name != NULL &&
                (strstr(name, "play_joystick") != NULL || strstr(name, "R36S") != NULL);
  if (g_face_swap)
    fox_log("gamepad: %s labels its X and Y face buttons the other way round; swapped", name);
  fox_log("gamepad: %s, unmapped - %d axes, %d buttons, %d hats on the generic layout",
          name ? name : "?", g_raw_axes, g_raw_buttons, g_raw_hats);
  return true;
}

static void pad_census(void) {
  int n = SDL_NumJoysticks();
  if (n < 0) {
    fox_log("gamepad: SDL cannot count joysticks: %s", SDL_GetError());
    return;
  }
  fox_log("gamepad: %d joystick%s", n, n == 1 ? "" : "s");
  for (int i = 0; i < n; ++i) {
    const char *name = SDL_JoystickNameForIndex(i);
    fox_log("  [%d] %s %04x:%04x %s", i, name ? name : "(unnamed)",
            SDL_JoystickGetDeviceVendor(i), SDL_JoystickGetDeviceProduct(i),
            SDL_IsGameController(i) ? "mapped" : "unmapped");
  }
}

static void open_first_pad(bool first) {
  if (g_pad || g_raw) return;
  int n = SDL_NumJoysticks();
  if (n < 0) return; /* the census already said why */
  /* Mapped first: a database entry knows which stick is which. The handheld reports
     a play_joystick with no vendor id, so the raw path below is the usual one there. */
  for (int i = 0; i < n; ++i) {
    if (!SDL_IsGameController(i)) continue;
    g_pad = SDL_GameControllerOpen(i);
    if (g_pad) {
      fox_log("gamepad: using %s (mapped)", SDL_GameControllerName(g_pad));
      return;
    }
    fox_log("gamepad: %s is mapped but would not open: %s",
            SDL_JoystickNameForIndex(i) ? SDL_JoystickNameForIndex(i) : "?", SDL_GetError());
  }
  for (int i = 0; i < n; ++i) {
    if (SDL_IsGameController(i)) continue; /* already tried above */
    if (open_raw(i)) return;
    fox_log("gamepad: %s would not open: %s",
            SDL_JoystickNameForIndex(i) ? SDL_JoystickNameForIndex(i) : "?", SDL_GetError());
  }
  if (n == 0 && first) fox_log("gamepad: none found, using keyboard");
}

void input_init(void) {
  /* SDL will not so much as count a joystick until the subsystem is up, and it
   * returns zero rather than an error, which reads exactly like "no pad plugged
   * in". Video is initialized before this; audio already adds itself the same way. */
  if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
    fox_log("gamepad: joystick subsystem unavailable: %s", SDL_GetError());
    return;
  }
  load_controller_db();
  pad_census();
  open_first_pad(true);
}

void input_shutdown(void) { close_pad(); }

bool input_has_controller(void) { return g_pad != NULL || g_raw != NULL; }

void input_set_mouse_capture(bool on) {
  g_capture = on;
  SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
}

void input_new_frame(float dt) { g_dt = dt > 0.0f ? dt : 1.0f / 60.0f; }

/* --------------------------------------------------------------- pad access */

static bool pad_button(int logical) {
  if (logical < 0) return false;
  if (g_pad) return SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)logical) != 0;
  if (!g_raw) return false;
  /* Many small pads report the dpad as a hat rather than four buttons. */
  if (logical >= 11 && logical <= 14 && g_raw_hats > 0) {
    static const Uint8 want[4] = {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT};
    if (SDL_JoystickGetHat(g_raw, 0) & want[logical - 11]) return true;
  }
  if (logical >= (int)(sizeof(k_raw_btn) / sizeof(k_raw_btn[0]))) return false;
  int raw = k_raw_btn[logical];
  /* On a pad whose shell labels run against its kernel numbers, the two face
   * buttons trade places so the logical X / Y stay honest to the player. */
  if (g_face_swap && logical == SDL_CONTROLLER_BUTTON_X) raw = k_raw_btn[SDL_CONTROLLER_BUTTON_Y];
  else if (g_face_swap && logical == SDL_CONTROLLER_BUTTON_Y)
    raw = k_raw_btn[SDL_CONTROLLER_BUTTON_X];
  return raw >= 0 && raw < g_raw_buttons && SDL_JoystickGetButton(g_raw, raw) != 0;
}

static float pad_axis(int logical) {
  if (g_pad) return (float)SDL_GameControllerGetAxis(g_pad, (SDL_GameControllerAxis)logical) / 32767.0f;
  if (!g_raw) return 0.0f;
  int raw = -1;
  switch (logical) {
    case SDL_CONTROLLER_AXIS_LEFTX: raw = 0; break;
    case SDL_CONTROLLER_AXIS_LEFTY: raw = 1; break;
    case SDL_CONTROLLER_AXIS_RIGHTX: raw = g_raw_axes > 2 ? 2 : -1; break;
    case SDL_CONTROLLER_AXIS_RIGHTY: raw = g_raw_axes > 3 ? 3 : -1; break;
    /* Two-axis sticks only: the right stick is not there, so nothing is pressed. */
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: raw = g_raw_axes > 4 ? 4 : -1; break;
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: raw = g_raw_axes > 5 ? 5 : -1; break;
    default: break;
  }
  if (raw < 0 || raw >= g_raw_axes) return 0.0f;
  return (float)SDL_JoystickGetAxis(g_raw, raw) / 32767.0f;
}

static bool mouse_button(Uint8 which) {
  if (SDL_GetMouseState(NULL, NULL) & which) return true;
  return false;
}

/* ------------------------------------------------------------------ pumping */

static void set_down(Intent *in, Action a) {
  if (a >= 0 && a < ACT_COUNT) in->act[a] = true;
}

static void resolve_edges(Intent *in) {
  for (int a = 0; a < ACT_COUNT; ++a) {
    in->press[a] = in->act[a] && !g_held[a];
    g_held[a] = in->act[a];
  }
}

static bool key_down(int key) {
  (void)key;
#if KEYBOARD_ON
  if (!key) return false;
  SDL_Scancode sc = SDL_GetScancodeFromKey((SDL_Keycode)key);
  if (sc == SDL_SCANCODE_UNKNOWN) return false;
  int n = 0;
  const Uint8 *st = SDL_GetKeyboardState(&n);
  return st && (int)sc >= 0 && (int)sc < n && st[sc] != 0;
#else
  return false;
#endif
}

bool input_pump(Intent *in) {
  memset(in, 0, sizeof(*in));
  in->hotbar_pick = -1;
  in->dt = g_dt;
  in->mouse_captured = g_capture;
  /* A wireless pad answers whenever it feels like it and the add event is easy to
   * miss while a menu owns the loop, so look again every couple of seconds until
   * one is there. Quietly, because nothing happening is the normal case. */
  if (!input_has_controller()) {
    g_pad_retry -= g_dt;
    if (g_pad_retry <= 0.0f) {
      g_pad_retry = 2.0f;
      open_first_pad(false);
    }
  }
  /* Some handhelds mirror pad buttons onto the keyboard as well, so one press of X
   * reaches us as a controller button and a key event at the same time. Key events
   * are therefore buffered instead of acted on here: once the pad state has been
   * sampled below, a key that arrived while any pad button is down is the same press
   * seen twice and only the pad copy is kept. On the device build there is no
   * keyboard at all (KEYBOARD_ON 0), so this buffering has nothing to do there. */
  SDL_Keycode keyev[8];
  int nkeyev = 0;

  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    switch (e.type) {
      case SDL_QUIT:
      case SDL_APP_TERMINATING:
        in->quit = true;
        break;
      case SDL_CONTROLLERDEVICEADDED:
      case SDL_JOYDEVICEADDED:
        /* A pad hot-plugged after boot: whatever is unmapped today may be the one
         * the player just plugged in, so look again from the top. */
        close_pad();
        open_first_pad(true);
        pad_census();
        break;
      case SDL_CONTROLLERDEVICEREMOVED:
      case SDL_JOYDEVICEREMOVED: {
        SDL_JoystickID id = (e.type == SDL_CONTROLLERDEVICEREMOVED) ? e.cdevice.which
                                                                     : e.jdevice.which;
        SDL_Joystick *now = g_pad ? SDL_GameControllerGetJoystick(g_pad) : g_raw;
        if (now && SDL_JoystickInstanceID(now) == id) {
          close_pad();
          open_first_pad(true);
        }
        break;
      }
      case SDL_KEYDOWN:
#if KEYBOARD_ON
        if (e.key.repeat) break; /* auto-repeat is the OS's, not sixty presses a second */
        if (nkeyev < (int)(sizeof(keyev) / sizeof(keyev[0]))) keyev[nkeyev++] = e.key.keysym.sym;
#endif
        break;
      case SDL_MOUSEBUTTONDOWN:
        if (!g_capture && e.button.button == SDL_BUTTON_LEFT) input_set_mouse_capture(true);
        break;
      case SDL_MOUSEWHEEL:
        if (e.wheel.y > 0) in->hotbar_pick = -2; /* handled below as "previous" */
        else if (e.wheel.y < 0) in->hotbar_pick = -3;
        break;
      default:
        break;
    }
  }

  /* --- pad button edges, for the rebind capture ---
   * Sampled from held state rather than events so a raw evdev pad reports the
   * same edges a mapped one does. The first button that goes down this frame is
   * the capture candidate; the rest are ordinary held state below. */
  for (int i = 0; i < 15; ++i) {
    bool cur = pad_button(i);
    if (cur && !g_btn_held[i] && !in->raw_btn_hit) {
      in->raw_btn = i;
      in->raw_btn_hit = true;
    }
    g_btn_held[i] = cur;
  }

  /* Any pad button down means the pad is in hand, so the keyboard goes dormant for
   * the frame: buffered key events are then the pad's mirrored echo and must not
   * fire the action bound to that letter as well. No pad button down, and the
   * keyboard works exactly as before. */
  bool pad_any = false;
  for (int i = 0; i < 15; ++i)
    if (pad_button(i)) {
      pad_any = true;
      break;
    }

  for (int i = 0; i < nkeyev && !pad_any; ++i) {
    in->raw_key = keyev[i];
    in->raw_key_hit = true;
    if (keyev[i] == SDLK_TAB) {
      input_set_mouse_capture(!g_capture);
      continue;
    }
    if (keyev[i] >= SDLK_1 && keyev[i] <= SDLK_9) {
      in->hotbar_pick = keyev[i] - SDLK_1;
    } else if (keyev[i] == SDLK_0) {
      in->hotbar_pick = 9; /* the ten slots, 1..9 then 0 */
    }
  }

  /* --- held state, sampled rather than event driven ---
   * Nothing above records a press: keys, pad buttons and the mouse are all read
   * from current state here, so a key that is still down stays down and one that
   * is not stops, no matter which of the three reported it last. The keyboard half
   * stays dormant while a pad button is down, same rule as the buffered keys. */
  for (int a = 0; a < ACT_COUNT; ++a) {
    const Bind *b = &cfg.binds[a];
    if (!pad_any && (key_down(b->key) || key_down(b->key2))) set_down(in, (Action)a);
    if (pad_button(b->btn) || pad_button(b->btn2)) set_down(in, (Action)a);
  }
  if (mouse_button(SDL_BUTTON_LMASK)) set_down(in, ACT_BREAK);
  if (mouse_button(SDL_BUTTON_RMASK)) set_down(in, ACT_PLACE);
  if (mouse_button(SDL_BUTTON_MIDDLE)) set_down(in, ACT_PICK);
  bool tl = pad_axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 0.5f;
  bool tr = pad_axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 0.5f;
  if (tl) set_down(in, ACT_PICK);
  /* L2 / R2 press edges for the inventory category tabs. A keyboard has no
   * triggers, so [ and ] give it the same dedicated tab keys; dormant while
   * a pad button is held, like every other key. */
  in->trig_l_press = tl && !g_trig_l_held;
  in->trig_r_press = tr && !g_trig_r_held;
  bool kl = key_down('['), kr = key_down(']');
  if (!pad_any) {
    in->trig_l_press = in->trig_l_press || (kl && !g_tab_key_l);
    in->trig_r_press = in->trig_r_press || (kr && !g_tab_key_r);
  }
  g_tab_key_l = kl;
  g_tab_key_r = kr;
  g_trig_l_held = tl;
  g_trig_r_held = tr;
  resolve_edges(in);

  /* --- analog --- */
  float mx = 0.0f, mz = 0.0f, lx = 0.0f, ly = 0.0f;
  float a0 = pad_axis(SDL_CONTROLLER_AXIS_LEFTX), a1 = pad_axis(SDL_CONTROLLER_AXIS_LEFTY);
  float a2 = pad_axis(SDL_CONTROLLER_AXIS_RIGHTX), a3 = pad_axis(SDL_CONTROLLER_AXIS_RIGHTY);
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
    if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) lx -= 1.0f;
    if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) lx += 1.0f;
    if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_UP)) ly += 1.0f;
    if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) ly -= 1.0f;
  }

  /* Keyboard movement. The pad feeds an analog stick, keys feed the same axes at full
     deflection so walking feels identical apart from having no gradient. Dormant
     while a pad button is held, so a mirrored key cannot walk as well as the stick. */
  if (!pad_any) {
    if (key_down('w') || key_down(SDLK_UP)) mz += 1.0f;
    if (key_down('s') || key_down(SDLK_DOWN)) mz -= 1.0f;
    if (key_down('d') || key_down(SDLK_RIGHT)) mx += 1.0f;
    if (key_down('a') || key_down(SDLK_LEFT)) mx -= 1.0f;
  }

  /* Mouse turning is a displacement for this frame, not a rate, so it joins after
     the sticks are scaled by dt below. Pushing the mouse down looks down. */
  float m_dx = 0.0f, m_dy = 0.0f;
  if (g_capture) {
    int mdx = 0, mdy = 0;
    SDL_GetRelativeMouseState(&mdx, &mdy);
    float ms = cfg.look_sens_x / 260.0f;
    m_dx = (float)mdx * ms;
    m_dy = (float)-mdy * ms * (cfg.invert_y ? -1.0f : 1.0f);
  }

  in->move_x = fox_clampf(mx, -1.0f, 1.0f);
  in->move_z = fox_clampf(mz, -1.0f, 1.0f);
  in->look_x = lx * cfg.look_sens_x * g_dt + m_dx;
  in->look_y = ly * cfg.look_sens_y * g_dt + m_dy;

  /* --- menu cursor: dpad or left stick on the pad, arrows or WASD on keys --- */
  bool nu = false, nd = false, nl = false, nr = false;
  if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_UP)) nu = true;
  if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) nd = true;
  if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) nl = true;
  if (pad_button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) nr = true;
  if (a0 <= -0.6f) nl = true;
  if (a0 >= 0.6f) nr = true;
  /* The stick signs match walking: left stick Y is negative when pushed up,
   * so up on the stick is up in the menu. The old comparisons assumed the
   * opposite and ran the menus backwards against the stick. */
  if (a1 <= -0.6f) nu = true;
  if (a1 >= 0.6f) nd = true;
  if (!pad_any) { /* same dormancy rule: arrows/WASD sleep while a pad button is held */
    if (key_down(SDLK_UP) || key_down('w')) nu = true;
    if (key_down(SDLK_DOWN) || key_down('s')) nd = true;
    if (key_down(SDLK_LEFT) || key_down('a')) nl = true;
    if (key_down(SDLK_RIGHT) || key_down('d')) nr = true;
  }
  in->nav_up = nu && !g_nav_up;
  in->nav_down = nd && !g_nav_down;
  in->nav_left = nl && !g_nav_left;
  in->nav_right = nr && !g_nav_right;
  in->hold_up = nu;
  in->hold_down = nd;
  in->hold_left = nl;
  in->hold_right = nr;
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
