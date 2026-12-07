/* Foxcraft - the mixer.
 *
 * A triangle wave and a filtered noise generator are enough for every sound a
 * block game needs, and they cost nothing on a Cortex-A35: one 256-sample
 * block is roughly 60 microseconds even with all six voices busy, against a
 * frame budget of 16 milliseconds.
 */
#include "sound.h"
#include "util.h"

#include <math.h>
#include <string.h>

#define BLOCK_N ((int)(sizeof(((Sound *)0)->block) / sizeof(((Sound *)0)->block[0])))
#define LATENCY_LIMIT 0.15f /* seconds of audio we are willing to hold */

typedef struct {
  int16_t dur_ms;
  float f0, f1;  /* pitch sweep across the effect    */
  float cut;     /* noise low-pass, 0..1             */
  uint8_t tone;  /* oscillator layer on or off       */
  uint8_t noise; /* noise layer on or off            */
  int16_t gain;  /* 0..1000                          */
} Recipe;

/* Written by ear; the numbers are levels and pitches, not measurements. */
static const Recipe k_recipe[SFX_COUNT] = {
    /* BREAK  */ {110, 260.0f, 120.0f, 0.30f, 1, 1, 620},
    /* PLACE  */ {90, 180.0f, 90.0f, 0.16f, 1, 1, 520},
    /* STEP   */ {55, 150.0f, 90.0f, 0.42f, 0, 1, 300},
    /* JUMP   */ {90, 300.0f, 520.0f, 0.05f, 1, 0, 300},
    /* LAND   */ {130, 150.0f, 70.0f, 0.12f, 1, 1, 560},
    /* VIEW   */ {160, 420.0f, 700.0f, 0.55f, 0, 1, 260},
    /* MENU   */ {40, 620.0f, 620.0f, 0.02f, 1, 0, 220},
    /* SELECT */ {90, 500.0f, 820.0f, 0.02f, 1, 0, 320},
    /* FLY    */ {200, 180.0f, 340.0f, 0.70f, 0, 1, 240},
};

static uint32_t nxor(uint32_t *s) {
  uint32_t x = *s;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *s = x;
  return x;
}

bool sound_init(Sound *s, int rate, float volume) {
  memset(s, 0, sizeof(*s));
  s->volume = fox_clampf(volume, 0.0f, 1.0f);
  s->rate = rate > 0 ? rate : 22050;

  /* The rest of the game brings up video and gamepad only, so ask for audio
     here: SDL_OpenAudioDevice will not initialise the subsystem itself. */
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
    SDL_Log("audio: %s (continuing silent)", SDL_GetError());
    return false;
  }

  SDL_AudioSpec want, have;
  memset(&want, 0, sizeof(want));
  want.freq = s->rate;
  want.format = AUDIO_S16SYS;
  want.channels = 1;
  want.samples = 512;
  /* Left without a device is normal here: a headless run, or a box with no
     output. SDL_Log because there is nothing else to write to on a console. */
  SDL_AudioDeviceID dev =
      SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
  if (!dev) {
    SDL_Log("audio: %s (continuing silent)", SDL_GetError());
    return false;
  }
  s->dev = dev;
  s->rate = have.freq;
  s->enabled = 1;
  for (int i = 0; i < SOUND_VOICES; ++i) s->v[i].ns = (uint32_t)(i + 1) * 0x9e3779b1u;
  SDL_PauseAudioDevice(dev, 0);
  fox_log("sound: %d Hz mono, %d voices", s->rate, SOUND_VOICES);
  return true;
}

void sound_shutdown(Sound *s) {
  if (s->dev) SDL_CloseAudioDevice(s->dev);
  s->dev = 0;
  s->enabled = 0;
}

void sound_set_volume(Sound *s, float volume) { s->volume = fox_clampf(volume, 0.0f, 1.0f); }

void sound_set_enabled(Sound *s, int enabled) {
  if (!s->dev) return;
  s->enabled = enabled ? 1 : 0;
  SDL_PauseAudioDevice(s->dev, s->enabled ? 0 : 1);
  if (!s->enabled) SDL_ClearQueuedAudio(s->dev);
}

int sound_enabled(const Sound *s) { return s->enabled && s->dev != 0; }

void sound_play(Sound *s, Sfx which) {
  if (!sound_enabled(s) || (int)which < 0 || which >= SFX_COUNT) return;

  /* Several blocks per second would otherwise stack into a buzz. */
  for (int i = 0; i < SOUND_VOICES; ++i) {
    const Voice *v = &s->v[i];
    if (v->live && v->sfx == (int)which && v->t < s->rate / 40) return;
  }

  int slot = -1, oldest = -1, oldest_t = -1;
  for (int i = 0; i < SOUND_VOICES; ++i) {
    if (!s->v[i].live) {
      slot = i;
      break;
    }
    if (s->v[i].t > oldest_t) {
      oldest_t = s->v[i].t;
      oldest = i;
    }
  }
  if (slot < 0) slot = oldest; /* steal the longest-running voice */

  const Recipe *r = &k_recipe[which];
  Voice *v = &s->v[slot];
  memset(v, 0, sizeof(*v));
  v->live = 1;
  v->sfx = (int)which;
  v->dur = (int)((int64_t)r->dur_ms * s->rate / 1000);
  if (v->dur < 8) v->dur = 8;
  v->f = r->f0;
  v->ns = v->ns ? v->ns : 0x9e3779b1u;
  v->gain = (float)r->gain / 1000.0f;
}

static void mix_block(Sound *s, int n) {
  for (int i = 0; i < n; ++i) s->block[i] = 0;

  for (int vi = 0; vi < SOUND_VOICES; ++vi) {
    Voice *v = &s->v[vi];
    if (!v->live) continue;
    const Recipe *r = &k_recipe[v->sfx];
    const float inv_dur = 1.0f / (float)v->dur;
    const float master = v->gain * s->volume;

    for (int i = 0; i < n && v->live; ++i) {
      float t = (float)v->t * inv_dur;
      /* 4 ms in, then a decay that reaches about a tenth by the end. */
      float attack = fox_clampf((float)v->t / (0.004f * (float)s->rate), 0.0f, 1.0f);
      float env = attack * expf(-3.2f * t);
      float out = 0.0f;

      if (r->tone) {
        v->f = fox_lerp(r->f0, r->f1, t);
        v->phase += v->f / (float)s->rate;
        v->phase -= floorf(v->phase);
        out += 1.0f - 4.0f * fabsf(v->phase - 0.5f);
      }
      if (r->noise) {
        float white = ((float)(nxor(&v->ns) >> 8) / 8388608.0f) - 1.0f;
        v->lp += r->cut * (white - v->lp);
        out += v->lp * 1.6f;
      }

      float y = out * env * master * 30000.0f;
      int iy = (int)y;
      int acc = s->block[i] + iy;
      if (acc > 32000) acc = 32000;
      if (acc < -32000) acc = -32000;
      s->block[i] = (int16_t)acc;

      v->t++;
      if (v->t >= v->dur) {
        v->live = 0;
        /* Leave the noise state alone: it is the seed for the next effect. */
      }
    }
  }
}

void sound_frame(Sound *s, float dt) {
  if (!sound_enabled(s)) return;

  s->carry += fox_clampf(dt, 0.0f, 0.25f) * (float)s->rate;
  if (s->carry > (float)s->rate * LATENCY_LIMIT * 2.0f) s->carry = 0.0f; /* stalled: drop it */

  int made = 0;
  while (s->carry >= (float)BLOCK_N && made < 2) {
    mix_block(s, BLOCK_N);
    if (SDL_QueueAudio(s->dev, s->block, (Uint32)(BLOCK_N * (int)sizeof(int16_t))) < 0) {
      /* Usually "device disconnected". Stop trying rather than log every frame. */
      SDL_Log("audio: queue failed (%s), muting", SDL_GetError());
      s->enabled = 0;
      return;
    }
    s->carry -= (float)BLOCK_N;
    made++;
    if ((int)SDL_GetQueuedAudioSize(s->dev) > s->rate * (int)(LATENCY_LIMIT * 2)) {
      s->carry = 0.0f;
      break;
    }
  }
}
