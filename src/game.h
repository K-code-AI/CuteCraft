/* Foxcraft - the game loop glue: streaming, interaction, time of day. */
#ifndef FOX_GAME_H
#define FOX_GAME_H

#include "animals.h"
#include "hud.h"
#include "player.h"
#include "renderer.h"
#include "world.h"

typedef enum { FOX_LOAD = 0, FOX_PLAY, FOX_PAUSE } GameState;

typedef struct {
  World world;
  Renderer rend;
  GLuint tex_atlas, tex_font;
  Hud hud;
  Player player;
  Herd herd;
  Sky sky;
  GameState state;

  float time_of_day; /* 0..1 */
  double elapsed;
  float sim_alpha; /* how far this render is into the last sim step */
  int screen_w, screen_h;

  int fps;
  float fps_acc;
  int fps_frames;
  int draws_last_frame;
  int tris_last_frame;

  char status[96];
  float status_time;
  bool want_save;
  bool want_quit;
} Game;

bool game_init(Game *g, WorldPreset preset, uint32_t seed);
void game_free(Game *g);
/* One simulation step plus a frame. dt is clamped by the caller. */
void game_frame(Game *g, const Intent *in, float dt);
void game_draw(Game *g);

#endif /* FOX_GAME_H */
