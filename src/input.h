/* CuteCraft - input: gamepad first, keyboard and mouse as the desktop fallback.
 *
 * Produces an Intent each frame so the simulation never talks to SDL directly.
 */
#ifndef FOX_INPUT_H
#define FOX_INPUT_H

#include "cfg.h"
#include <SDL.h>
#include <stdbool.h>

typedef struct {
  float move_x, move_z; /* strafe, forward; -1..1 with deadzone applied */
  float look_x, look_y; /* radians to add this frame */
  bool act[ACT_COUNT];  /* held */
  bool press[ACT_COUNT];/* pressed this frame */
  int hotbar_pick;      /* 0..9 from number keys, -1 otherwise */
  bool quit;
  bool mouse_captured;
  float dt;

  /* L2 / R2 press edges: the inventory reads these to cycle category tabs. */
  bool trig_l_press, trig_r_press;

  /* Cursor edges for the menus. The D-pad belongs to the hotbar while playing,
   * so menus read these raw edges instead: dpad or left stick on the pad, arrow
   * keys on the keyboard. nav_up and nav_down are also filled from W/S, which
   * walk needs and no menu does. The hold_ versions are the raw held state, for
   * menus that want tap-to-step plus hold-to-scroll (the form carousel). */
  bool nav_up, nav_down, nav_left, nav_right;
  bool hold_up, hold_down, hold_left, hold_right;

  /* The first raw key and pad button pressed this frame, edges only. The Settings
   * page consumes these to rebind actions; everything else ignores them. */
  int raw_key;
  bool raw_key_hit;
  int raw_btn;
  bool raw_btn_hit;
} Intent;

void input_init(void);
void input_shutdown(void);
void input_new_frame(float dt);
bool input_pump(Intent *in); /* false when the window is closing */
void input_set_mouse_capture(bool on);
bool input_has_controller(void);

#endif /* FOX_INPUT_H */
