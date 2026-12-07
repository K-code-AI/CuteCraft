/* CuteCraft - offline probe for the mixer.
 *
 * "This step is too harsh" is a claim about amplitude, bandwidth and length, so
 * the probe measures those three rather than trusting an ear in a terminal: it
 * drives mix_block() one block at a time, writes the samples to a WAV, and
 * prints peak, RMS, how long the tail takes to fall under a hundredth of the
 * peak, the zero-crossing rate, a plain DFT's split of energy across three
 * bands, and the jump left behind when the effect stops.
 *
 * sound.c is included, not linked. The game hands samples straight to
 * SDL_QueueAudio, which cannot be read back from our side, so the probe has to
 * call the mixer itself; the device id it puts in the struct is a fake that only
 * satisfies sound_enabled(), and sound_frame() is never reached, so no output is
 * opened and this runs unchanged on a box with no audio at all.
 *
 * Build it against whichever sound.c you want to judge, first on the -I list:
 *
 *   gcc -O2 -Ibuild/oldsnd -Isrc -o build/soundtest-old tools/soundtest.c src/util.c $(pkg-config --cflags --libs sdl2) -lm
 */
#include "sound.c"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#define RENDER_MAX 16384  /* plenty for the longest effect in the table */
#define DFT_MAX 4096      /* a plain DFT is O(N^2); this keeps one run under a blink */

typedef struct {
  int n;        /* samples of sound */
  double peak;  /* largest magnitude, in int16 units */
  double rms;
  double dur_ms;   /* until the 1 ms envelope drops under 1% of the peak */
  double zcr_hz;   /* sign changes per second across the sound */
  double dom_hz;   /* loudest DFT bin above the range a speaker can show */
  double cent;     /* energy-weighted mean frequency: brightness in one number */
  double lo, mid, hi; /* energy share under 600 Hz, 600..2000 Hz, over 2000 Hz */
  double jump;     /* size of the step to silence when the voice retires */
  double dbfs;     /* unweighted level, and */
  double dba;      /* the same level through the A curve, so 120 Hz is judged as quietly as an ear judges it */
} Stats;

static Sound s_mix;
static int s_rate = 22050;

/* Indexed by Sfx, so the order here is the order in sound.h. */
static const char *const k_name[SFX_COUNT] = {"break", "place",  "step",  "jump",   "land",
                                              "view",  "menu",   "select", "flight"};

/* A mixer that never met SDL. The seed goes into every voice so a run of the
 * same effect can be replayed exactly, which matters because the probe is
 * supposed to be able to compare two versions of the synthesis. */
static void rig_reset(uint32_t seed) {
  memset(&s_mix, 0, sizeof(s_mix));
  s_mix.rate = s_rate;
  s_mix.volume = 1.0f;
  s_mix.enabled = 1;
  s_mix.dev = 1; /* not a device, just non-zero */
  for (int i = 0; i < SOUND_VOICES; ++i) s_mix.v[i].ns = seed + (uint32_t)i * 0x9e3779b1u;
}

static int any_live(void) {
  for (int i = 0; i < SOUND_VOICES; ++i)
    if (s_mix.v[i].live) return 1;
  return 0;
}

/* One effect from a silent mixer, trimmed of the whole blocks of nothing after
 * it so the numbers describe the sound and not the queue. */
static int render(Sfx which, uint32_t seed, int16_t *out, int cap) {
  rig_reset(seed);
  sound_play(&s_mix, which);
  int n = 0;
  while (any_live() && n + BLOCK_N <= cap) {
    mix_block(&s_mix, BLOCK_N);
    memcpy(out + n, s_mix.block, sizeof(int16_t) * (size_t)BLOCK_N);
    n += BLOCK_N;
  }
  while (n > 0 && out[n - 1] == 0) n--;
  return n;
}

static void stats_measure(const int16_t *x, int n, Stats *st) {
  memset(st, 0, sizeof(*st));
  st->n = n;
  if (n <= 0) return;

  double sum = 0.0;
  for (int i = 0; i < n; ++i) {
    double a = fabs((double)x[i]);
    if (a > st->peak) st->peak = a;
    sum += (double)x[i] * (double)x[i];
  }
  st->rms = sqrt(sum / (double)n);
  st->jump = fabs((double)x[n - 1]); /* the sample after this one is silence */

  /* The tail is a loudness question, so it is answered on a 1 ms envelope
   * instead of on single samples, where one loud sample would count as audible. */
  const int win = s_rate / 1000;
  int last = 0;
  for (int w0 = 0; w0 < n; w0 += win) {
    int w1 = w0 + win < n ? w0 + win : n;
    double m = 0.0;
    for (int i = w0; i < w1; ++i) {
      double a = fabs((double)x[i]);
      if (a > m) m = a;
    }
    if (m >= 0.01 * st->peak) last = w1;
  }
  st->dur_ms = 1000.0 * (double)last / (double)s_rate;

  int cross = 0;
  for (int i = 1; i < last; ++i)
    if ((x[i] >= 0) != (x[i - 1] >= 0)) cross++;
  st->zcr_hz = last > 0 ? 0.5 * (double)cross / ((double)last / (double)s_rate) : 0.0;
}

/* Plain O(N^2) DFT, one bin at a time with a rotating twiddle. A radix-2 FFT
 * would be faster and would need a bit table and a windowing argument; the
 * probe runs a handful of times per build and the bins come out in Hz with no
 * further work, which is worth more here than the speed. */
static void spectrum(const int16_t *x, int n, double *mag, int *out_bins, int *out_n) {
  int N = DFT_MAX;
  while (N > 64 && N > n) N >>= 1;
  double *hann = (double *)malloc(sizeof(double) * (size_t)N);
  for (int j = 0; j < N; ++j) hann[j] = 0.5 - 0.5 * cos(2.0 * M_PI * (double)j / (double)(N - 1));

  int half = N / 2;
  for (int k = 1; k <= half; ++k) {
    double w = 2.0 * M_PI * (double)k / (double)N;
    double cr = cos(w), sr = sin(w);
    double wr = 1.0, wi = 0.0, re = 0.0, im = 0.0;
    for (int j = 0; j < N; ++j) {
      double v = (double)x[j] * hann[j];
      re += v * wr;
      im += v * wi;
      double nr = wr * cr - wi * sr;
      wi = wr * sr + wi * cr;
      wr = nr;
    }
    mag[k] = sqrt(re * re + im * im);
  }
  mag[0] = 0.0;
  free(hann);
  *out_bins = half;
  *out_n = N;
}

/* IEC 61672 A-weighting, normalized to 1 at 1 kHz. The step is mostly below
 * 200 Hz and a handheld speaker barely moves at those frequencies, so the plain
 * RMS of a step and of a break are not comparable loudnesses and this is. */
static double a_weight(double f) {
  double f2 = f * f;
  return (12194.0 * 12194.0 * f2 * f2) /
         ((f2 + 20.6 * 20.6) * sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) *
          (f2 + 12194.0 * 12194.0));
}

static void spectrum_apply(const int16_t *x, int n, Stats *st) {
  static double mag[DFT_MAX / 2 + 1];
  int half = 0, N = 0;
  spectrum(x, n, mag, &half, &N);
  double bin_hz = (double)s_rate / (double)N;

  double tot = 0.0, lo = 0.0, mid = 0.0, hi = 0.0, fw = 0.0;
  double wa = 0.0, wu = 0.0;
  double best = -1.0;
  for (int k = 1; k <= half; ++k) {
    double e = mag[k] * mag[k];
    double f = (double)k * bin_hz;
    if (f < 30.0) continue; /* inaudible, and loud enough to hide everything */
    tot += e;
    fw += f * e;
    wu += e;
    wa += e * a_weight(f) * a_weight(f);
    if (f < 600.0)
      lo += e;
    else if (f < 2000.0)
      mid += e;
    else
      hi += e;
    if (f >= 40.0 && mag[k] > best) {
      best = mag[k];
      st->dom_hz = f;
    }
  }
  /* The level columns are anchored on the time-domain rms, which is exact for
   the trimmed clip, and carry only the spectral *ratio* from the windowed DFT:
   a window changes total power in ways that a ratio does not. */
  if (wu > 0.0 && st->rms > 0.0) {
    st->dbfs = 20.0 * log10(st->rms / 32767.0);
    st->dba = st->dbfs + 10.0 * log10(wa / wu);
  }
  if (tot > 0.0) {
    st->cent = fw / tot;
    st->lo = 100.0 * lo / tot;
    st->mid = 100.0 * mid / tot;
    st->hi = 100.0 * hi / tot;
  }
}

static void wav_write(const char *dir, const char *name, const int16_t *x, int n) {
  char path[512];
  snprintf(path, sizeof(path), "%s/%s.wav", dir, name);
  FILE *f = fopen(path, "wb");
  if (!f) {
    printf("  (cannot write %s)\n", path);
    return;
  }
  int bytes = n * 2;
  int flen = 36 + bytes;
  unsigned char h[44];
  memcpy(h, "RIFF", 4);
  h[4] = (unsigned char)flen;
  h[5] = (unsigned char)(flen >> 8);
  h[6] = (unsigned char)(flen >> 16);
  h[7] = (unsigned char)(flen >> 24);
  memcpy(h + 8, "WAVEfmt ", 8);
  memset(h + 16, 0, 20);
  h[16] = 16;
  h[20] = 1; /* PCM */
  h[22] = 1; /* mono */
  h[24] = (unsigned char)s_rate;
  h[25] = (unsigned char)(s_rate >> 8);
  h[26] = (unsigned char)(s_rate >> 16);
  h[27] = (unsigned char)(s_rate >> 24);
  int byterate = s_rate * 2;
  h[28] = (unsigned char)byterate;
  h[29] = (unsigned char)(byterate >> 8);
  h[30] = (unsigned char)(byterate >> 16);
  h[31] = (unsigned char)(byterate >> 24);
  h[32] = 2;
  h[34] = 16;
  memcpy(h + 36, "data", 4);
  h[40] = (unsigned char)bytes;
  h[41] = (unsigned char)(bytes >> 8);
  h[42] = (unsigned char)(bytes >> 16);
  h[43] = (unsigned char)(bytes >> 24);
  fwrite(h, 1, sizeof(h), f);
  fwrite(x, sizeof(int16_t), (size_t)n, f);
  fclose(f);
}

static void row(const char *name, const Stats *st) {
  printf("%-8s %7.0f %6.0f %7.1f %8.0f %7.0f %8.0f %6.1f %7.1f %6.2f %8.0f %7.1f %7.1f\n", name,
         st->peak, st->rms, st->dur_ms, st->zcr_hz, st->dom_hz, st->cent, st->lo, st->mid, st->hi,
         st->jump, st->dbfs, st->dba);
}

/* Microseconds for one 256-sample block with all six voices running, which is
 * the number the mixer header quotes and the only case that could ever crowd a
 * frame. Filling the voices by hand is the way to get six copies of one effect
 * at once, which sound_play's own repeat guard deliberately refuses. */
static double bench(Sfx which, int blocks) {
  rig_reset(0x1234u);
  sound_play(&s_mix, which);
  for (int i = 1; i < SOUND_VOICES; ++i) {
    s_mix.v[i] = s_mix.v[0];
    s_mix.v[i].t = 0;
    s_mix.v[i].ns = (uint32_t)(i + 7) * 0x9e3779b1u;
  }
  double best = 1e30;
  for (int run = 0; run < 5; ++run) {
    double t0 = fox_now();
    for (int b = 0; b < blocks; ++b) {
      mix_block(&s_mix, BLOCK_N);
      for (int i = 0; i < SOUND_VOICES; ++i) s_mix.v[i].t = 0; /* never retire one */
    }
    double dt = fox_now() - t0;
    if (dt < best) best = dt;
  }
  return 1e6 * best / (double)blocks;
}

int main(int argc, char **argv) {
  const char *tag = "build";
  const char *wavdir = "build/sound";
  int do_bench = 1, only_step = 0;
  for (int i = 1; i < argc; ++i) {
    if (!strncmp(argv[i], "--tag=", 6))
      tag = argv[i] + 6;
    else if (!strncmp(argv[i], "--rate=", 7))
      s_rate = atoi(argv[i] + 7);
    else if (!strncmp(argv[i], "--wavdir=", 9))
      wavdir = argv[i] + 9;
    else if (!strcmp(argv[i], "--no-bench"))
      do_bench = 0;
    else if (!strcmp(argv[i], "--step"))
      only_step = 1;
    else {
      printf("usage: soundtest [--tag=NAME] [--rate=HZ] [--wavdir=DIR] [--no-bench] [--step]\n");
      return 2;
    }
  }
  if (s_rate < 8000 || s_rate > 96000) {
    printf("rate out of range: %d\n", s_rate);
    return 2;
  }

  static int16_t buf[RENDER_MAX];
  printf("== cutecraft sound probe  tag=%s  rate=%d Hz mono  volume=1.00 ==\n", tag, s_rate);
  printf("%-8s %7s %6s %7s %8s %7s %8s %6s %7s %6s %8s %7s %7s\n", "effect", "peak", "rms",
         "dur_ms", "zcr_hz", "dom_hz", "cent_hz", "<600%", "600-2k%", ">2k%", "end_jump", "dBFS",
         "dB(A)");

  /* A footfall lands a little differently every time, so judge the worst of
   * eight rather than whichever seed happened to come first. */
  int step_seeds = 8;
  int16_t best_step[RENDER_MAX];
  Stats best_step_st;
  memset(&best_step_st, 0, sizeof(best_step_st));
  double lo_peak = 1e30, hi_peak = 0.0;
  for (int i = 1; i <= step_seeds; ++i) {
    int n = render(SFX_STEP, (uint32_t)i * 0x5bd1e995u, buf, RENDER_MAX);
    Stats st;
    stats_measure(buf, n, &st);
    spectrum_apply(buf, n, &st);
    if (st.peak > hi_peak) hi_peak = st.peak;
    if (st.peak < lo_peak) lo_peak = st.peak;
    if (st.peak > best_step_st.peak) {
      best_step_st = st;
      memcpy(best_step, buf, sizeof(int16_t) * (size_t)n);
    }
  }
  row("step", &best_step_st);
  printf("  (8 footfalls: peak %.0f..%.0f)\n", lo_peak, hi_peak);
  if (!only_step) {
    for (int i = 1; i < SFX_COUNT; ++i) {
      int n = render((Sfx)i, 0x9e3779b1u, buf, RENDER_MAX);
      Stats st;
      stats_measure(buf, n, &st);
      spectrum_apply(buf, n, &st);
      row(k_name[i], &st);
      wav_write(wavdir, k_name[i], buf, n);
    }
    wav_write(wavdir, "step", best_step, best_step_st.n);
  } else {
    wav_write(wavdir, "step", best_step, best_step_st.n);
  }

  if (do_bench) {
    int blocks = 20000;
    printf("cost: 6 voices busy, per %d-sample block: step %.1f us, break %.1f us\n", BLOCK_N,
           bench(SFX_STEP, blocks), bench(SFX_BREAK, blocks));
  }
  return 0;
}
