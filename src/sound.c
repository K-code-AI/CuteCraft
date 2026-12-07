/* CuteCraft - the mixer.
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
  float decay;  /* e-folds across the effect; see the note in mix_block */
  float f0, f1;  /* pitch sweep across the effect    */
  float cut;     /* noise low-pass where it starts   */
  float cut1;    /* noise low-pass where it ends     */
  uint8_t tone;  /* oscillator layer on or off       */
  uint8_t noise; /* noise layer on or off            */
  uint8_t soft;  /* this is a body hitting the ground */
  float hiss;    /* noise layer against the tone layer */
  int16_t gain;  /* 0..1000                          */
} Recipe;

/* Written by ear and then argued with tools/soundtest, which prints what each
 * row actually measures. Only the STEP row was retuned; the rows around it kept
 * the numbers they shipped with, which is why most of them carry the same low
 * pass twice: an effect that does not darken wants one filter, not a sweep. */
static const Recipe k_recipe[SFX_COUNT] = {
    /* BREAK  */ {110, 3.2f, 260.0f, 120.0f, 0.30f, 0.30f, 1, 1, 0, 1.6f, 620},
    /* PLACE  */ {90, 3.2f, 180.0f, 90.0f, 0.16f, 0.16f, 1, 1, 0, 1.6f, 520},
    /* STEP   */ {105, 5.4f, 148.0f, 74.0f, 0.26f, 0.12f, 1, 1, 1, 13.0f, 110},
    /* JUMP   */ {90, 3.2f, 300.0f, 520.0f, 0.05f, 0.05f, 1, 0, 0, 1.6f, 300},
    /* LAND   */ {130, 3.2f, 150.0f, 70.0f, 0.12f, 0.12f, 1, 1, 0, 1.6f, 560},
    /* VIEW   */ {160, 3.2f, 420.0f, 700.0f, 0.55f, 0.55f, 0, 1, 0, 1.6f, 260},
    /* MENU   */ {40, 3.2f, 620.0f, 620.0f, 0.02f, 0.02f, 1, 0, 0, 1.6f, 220},
    /* SELECT */ {90, 3.2f, 500.0f, 820.0f, 0.02f, 0.02f, 1, 0, 0, 1.6f, 320},
    /* FLY    */ {200, 3.2f, 180.0f, 340.0f, 0.70f, 0.70f, 0, 1, 0, 1.6f, 240},
};

/* A footfall wants its hiss thrown off at twelve dB an octave, not the six a
 * single pole gives, and twelve dB is one filter state more than the Voice in
 * sound.h has room for. It waits here beside the recipe that asks for it rather
 * than in the struct every other effect would pay for. Only this file touches
 * voices and only the game loop calls into it -- SDL_QueueAudio means there is
 * no callback thread to agree with -- so a slot index is as safe here as it is
 * in the voice array itself. */
static float s_scuff[SOUND_VOICES];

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
  for (int i = 0; i < SOUND_VOICES; ++i) {
    s->v[i].ns = (uint32_t)(i + 1) * 0x9e3779b1u;
    s_scuff[i] = 0.0f;
  }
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
  s_scuff[slot] = 0.0f; /* a stolen voice must not inherit its filter's past */
  v->live = 1;
  v->sfx = (int)which;
  v->dur = (int)((int64_t)r->dur_ms * s->rate / 1000);
  if (v->dur < 8) v->dur = 8;
  v->f = r->f0;
  /* Walking is five footfalls a second, and five copies of the same low tone
   * starting at the same point of its cycle fuse into one note. A step has to
   * stay five separate thuds, so each one takes its starting phase from the
   * noise register, which is per voice and already wandering. */
  if (r->soft) v->phase = (float)(nxor(&v->ns) >> 8) / 16777216.0f;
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
    const float master = v->gain * s->volume * 30000.0f;
    const float inv_rate = 1.0f / (float)s->rate;
    /* The decay is the same curve every time round, so one pair of exponentials
     * per block buys out 256 of them with a running multiply, and re-anchoring
     * on the voice's true position each block keeps any drift inside one block
     * of rounding. This is what paid for the extra work the footfall needs. */
    float decay = expf(-r->decay * inv_dur);
    float d = expf(-r->decay * (float)v->t * inv_dur);
    float t = (float)v->t * inv_dur;
    const float attack_inv = 1.0f / ((r->soft ? 0.009f : 0.004f) * (float)s->rate);
    v->f = fox_lerp(r->f0, r->f1, t);
    const float df = (r->f1 - r->f0) * inv_dur;

    for (int i = 0; i < n && v->live; ++i) {
      /* A footfall lands rather than clicks, so its coming-in ramp is curved;
       * the linear one is what reads as the sharp edge of a synthetic burst. */
      float attack = fox_clampf((float)v->t * attack_inv, 0.0f, 1.0f);
      if (r->soft) attack = fox_smooth(attack);
      float env = attack * d;
      float out = 0.0f;

      if (r->tone) {
        v->phase += v->f * inv_rate;
        v->phase -= floorf(v->phase);
        out += 1.0f - 4.0f * fabsf(v->phase - 0.5f);
        v->f += df;
      }
      if (r->noise) {
        float white = ((float)(nxor(&v->ns) >> 8) / 8388608.0f) - 1.0f;
        /* The sweep closes the low pass as the effect runs, because a footfall
         * is a moment of contact: the scuff is bright for a few milliseconds
         * and the ground is what is still ringing after that. The other effects
         * have cut1 == cut, so for them these two lines are an exact no-op. */
        float cut = r->cut + (r->cut1 - r->cut) * (t * (2.0f - t));
        v->lp += cut * (white - v->lp);
        if (r->soft) {
          s_scuff[vi] += cut * (v->lp - s_scuff[vi]);
          /* The grit also gives up twice as fast in decibels as the thud under
           * it. Half of the old step's harshness survived to the end of the
           * effect, and nothing about a shoe settling into soil says "hiss". */
          out += s_scuff[vi] * r->hiss * env;
        } else {
          out += v->lp * r->hiss;
        }
      }

      float y = out * env * master;
      int iy = (int)y;
      int acc = s->block[i] + iy;
      if (acc > 32000) acc = 32000;
      if (acc < -32000) acc = -32000;
      s->block[i] = (int16_t)acc;

      v->t++;
      t += inv_dur;
      d *= decay;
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
