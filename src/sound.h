/* CuteCraft - procedural sound.
 *
 * No audio files and no decoder: every effect is one or two oscillators and a
 * noise generator, mixed into short blocks and handed to SDL_QueueAudio. That
 * keeps the port asset-free like the rest of the game, and the mixing cost is
 * a fraction of what one chunk mesh costs on the RK3326.
 *
 * Audio is optional everywhere. A device without an output, or an SDL build
 * that refuses to open one, must not stop the game from starting, so every
 * entry point becomes a no-op when Sound.enabled is 0.
 */
#ifndef FOX_SOUND_H
#define FOX_SOUND_H

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  SFX_BREAK = 0, /* a block comes loose            */
  SFX_PLACE,     /* a block goes back              */
  SFX_STEP,      /* a footfall on something        */
  SFX_JUMP,
  SFX_LAND,
  SFX_VIEW,      /* first person <-> third person  */
  SFX_MENU,      /* cursor moved                   */
  SFX_SELECT,    /* an entry chosen                */
  SFX_FLY,       /* creative flight on or off      */
  SFX_COUNT
} Sfx;

#define SOUND_VOICES 6

typedef struct {
  int live;
  int sfx;                /* which effect, indexes the recipe table  */
  int t;                  /* samples since the effect started        */
  int dur;                /* samples it lasts                        */
  float phase;            /* oscillator phase, 0..1                  */
  float f;                /* current pitch, Hz                       */
  float lp;               /* one-pole state for the noise            */
  uint32_t ns;            /* noise state, never zero                 */
  float gain;
} Voice;

typedef struct {
  SDL_AudioDeviceID dev;
  int rate;
  int enabled;
  float volume;  /* master, 0..1, from the config       */
  float carry;   /* samples asked for but not yet mixed */
  Voice v[SOUND_VOICES];
  int16_t block[256];
} Sound;

/* Opens the default output at `rate` Hz, mono. Returns false when there is no
 * audio, in which case the struct is left inert and safe to use. */
bool sound_init(Sound *s, int rate, float volume);
void sound_shutdown(Sound *s);

void sound_set_volume(Sound *s, float volume);
void sound_set_enabled(Sound *s, int enabled); /* the config's `sound` switch */
int sound_enabled(const Sound *s);

/* Starts an effect. Repeats of the same effect within a few milliseconds are
 * dropped so a fast block break cannot machine-gun the mixer. */
void sound_play(Sound *s, Sfx which);

/* Mixes and queues however many samples `dt` accounts for. Call once per
 * frame; it will not queue more than one block per frame unless the game
 * stalled, and it discards the backlog rather than building latency. */
void sound_frame(Sound *s, float dt);

#endif /* FOX_SOUND_H */
