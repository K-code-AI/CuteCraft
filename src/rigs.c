#include "rigs.h"
#include "atlas.h"
#include "util.h"

#include <math.h>
#include <string.h>

const char *species_name(Species s) {
  switch (s) {
    case SPECIES_RABBIT: return "rabbit";
    case SPECIES_CHICKEN: return "chicken";
    case SPECIES_DEER: return "deer";
    case SPECIES_FOX: return "fox";
    case SPECIES_BOAR: return "boar";
    case SPECIES_WOLF: return "wolf";
    case SPECIES_DUCK: return "duck";
    case SPECIES_EAGLE: return "eagle";
    case SPECIES_FISH: return "fish";
    case SPECIES_TURTLE: return "turtle";
    case SPECIES_PANDA: return "panda";
    case SPECIES_AXOLOTL: return "axolotl";
    case SPECIES_TIGER: return "tiger";
    case SPECIES_WHITE_TIGER: return "white tiger";
    default: return "creature";
  }
}

typedef struct {
  vec3 o;
  float s, cs, sn, yaw;
} RigFrame;

static void rf(RigFrame *f, vec3 pos, float yaw, float scale) {
  /* Rigs are authored facing -z, which is where yaw 0 looks. Headings turn a
     creature the way m4_dir does - (-sin yaw, -cos yaw) - which is the transpose of
     the plain rotation used for the part offsets just below and for each box's own
     spin in renderer_box. Carrying -yaw here keeps all three agreeing, so a
     creature's nose points where its feet take it instead of mirrored across X. */
  float ry = -yaw;
  f->o = pos;
  f->s = scale;
  f->yaw = ry;
  f->cs = cosf(ry);
  f->sn = sinf(ry);
}

static vec3 rp(const RigFrame *f, float x, float y, float z) {
  vec3 r;
  r.x = f->o.x + (x * f->cs - z * f->sn) * f->s;
  r.y = f->o.y + y * f->s;
  r.z = f->o.z + (x * f->sn + z * f->cs) * f->s;
  return r;
}

/* head parts additionally tilt around the neck */
static vec3 rp_head(const RigFrame *f, float pitch, float x, float y, float z) {
  float py = 0.48f, pz = -0.20f;
  float cp = cosf(pitch), sp = sinf(pitch);
  float dy = y - py, dz = z - pz;
  return rp(f, x, py + dy * cp - dz * sp, pz + dy * sp + dz * cp);
}

static int push(BoxInst *out, int n, int max, const RigFrame *f, float px, float py, float pz,
                float hx, float hy, float hz, int tile) {
  if (n >= max) return n;
  vec3 c = rp(f, px, py, pz);
  BoxInst *b = &out[n++];
  b->x = c.x;
  b->y = c.y;
  b->z = c.z;
  b->hx = hx * f->s;
  b->hy = hy * f->s;
  b->hz = hz * f->s;
  b->yaw = f->yaw;
  b->pitch = 0;
  b->tile = tile;
  b->r = b->g = b->b = b->a = 1.0f;
  return n;
}

/* same, but with the point already tilted for the head pitch */
static int push_h(BoxInst *out, int n, int max, const RigFrame *f, float pitch, float px, float py,
                  float pz, float hx, float hy, float hz, int tile) {
  if (n >= max) return n;
  vec3 c = rp_head(f, pitch, px, py, pz);
  BoxInst *b = &out[n++];
  b->x = c.x;
  b->y = c.y;
  b->z = c.z;
  b->hx = hx * f->s;
  b->hy = hy * f->s;
  b->hz = hz * f->s;
  b->yaw = f->yaw;
  b->pitch = pitch; /* turn the box with the head, not just slide it */
  b->tile = tile;
  b->r = b->g = b->b = b->a = 1.0f;
  return n;
}

static float leg_off(float phase, int quarter, float speed01, float reach) {
  return sinf(phase + quarter * 1.5707963f) * reach * speed01;
}

/* A pair of eyes on the front of a head.
 *
 * `face_z` is the authored z of that head's front face. `proud` is how far the
 * bead front stands off that face: enough to clear any muzzle, patch or nose
 * overlapping the eye footprint, so turning or pitching the head can never
 * slide another part in front of the eyes. The rest of the bead stays buried
 * in the head, so it is anchored rather than hovering, and it cannot come
 * loose when a rig is scaled. Three of the four rigs used to carry eyes placed
 * inside the head they belonged to: the box was there, and the depth test
 * simply never let you see it.
 *
 * `tilt` runs the bead through the head pitch, so a grazing deer looks down with
 * its face and not only its neck. */
static int push_eyes(BoxInst *out, int n, int max, const RigFrame *f, bool tilt, float pitch,
                     float face_z, float cy, float reach, float gap, float proud) {
  float cz = face_z - proud + reach;
  for (int i = 0; i < 2; ++i) {
    float x = (i == 0) ? gap : -gap;
    if (tilt)
      n = push_h(out, n, max, f, pitch, x, cy, cz, reach * 1.15f, reach, reach, TL_EYE);
    else
      n = push(out, n, max, f, x, cy, cz, reach * 1.15f, reach, reach, TL_EYE);
  }
  return n;
}

static int rig_fox(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float sway = sinf(ph * 0.5f) * 0.03f * (0.3f + sp);
  n = push(out, n, max, f, 0, 0.42f, 0.02f, 0.155f, 0.145f, 0.30f, TL_FUR_ORANGE);
  n = push(out, n, max, f, 0, 0.30f, 0.00f, 0.125f, 0.05f, 0.26f, TL_FUR_CREAM);
  /* head group */
  n = push_h(out, n, max, f, pitch, 0, 0.62f, -0.30f, 0.125f, 0.115f, 0.115f, TL_FUR_ORANGE);
  n = push_h(out, n, max, f, pitch, 0, 0.575f, -0.45f, 0.05f, 0.042f, 0.08f, TL_FUR_CREAM);
  n = push_h(out, n, max, f, pitch, 0, 0.595f, -0.53f, 0.022f, 0.018f, 0.02f, TL_FUR_BLACK);
  n = push_eyes(out, n, max, f, true, pitch, -0.415f, 0.655f, 0.026f, 0.062f, 0.02f);
  n = push_h(out, n, max, f, pitch, 0.085f, 0.66f, -0.385f, 0.018f, 0.022f, 0.012f, TL_FUR_BLACK);
  n = push_h(out, n, max, f, pitch, -0.085f, 0.66f, -0.385f, 0.018f, 0.022f, 0.012f, TL_FUR_BLACK);
  n = push_h(out, n, max, f, pitch, 0.075f, 0.78f, -0.25f, 0.042f, 0.075f, 0.018f, TL_FUR_ORANGE);
  n = push_h(out, n, max, f, pitch, -0.075f, 0.78f, -0.25f, 0.042f, 0.075f, 0.018f, TL_FUR_ORANGE);
  n = push_h(out, n, max, f, pitch, 0.075f, 0.775f, -0.268f, 0.026f, 0.05f, 0.006f, TL_EAR_INNER);
  n = push_h(out, n, max, f, pitch, -0.075f, 0.775f, -0.268f, 0.026f, 0.05f, 0.006f, TL_EAR_INNER);
  /* legs: front pair swings opposite the rear pair */
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.098f : -0.098f;
    float z = (i < 2) ? -0.19f : 0.22f;
    float off = leg_off(ph * 2.0f, (i == 0 || i == 3) ? 0 : 2, sp, 0.10f);
    float lift = fox_maxf(0.0f, cosf(ph * 2.0f + ((i == 0 || i == 3) ? 0.0f : 3.1415926f))) * 0.05f * sp;
    n = push(out, n, max, f, sx, 0.15f + lift * 0.5f, z + off, 0.05f, 0.15f, 0.055f, TL_FUR_DARK);
    n = push(out, n, max, f, sx, 0.035f + lift, z + off * 1.25f, 0.052f, 0.038f, 0.062f, TL_FUR_BLACK);
  }
  /* tail */
  n = push(out, n, max, f, sway, 0.50f, 0.31f, 0.065f, 0.065f, 0.13f, TL_FUR_ORANGE);
  n = push(out, n, max, f, sway * 1.6f, 0.56f, 0.43f, 0.06f, 0.06f, 0.10f, TL_FUR_ORANGE);
  n = push(out, n, max, f, sway * 2.2f, 0.62f, 0.53f, 0.055f, 0.055f, 0.085f, TL_TAIL_TIP);
  return n;
}

static int rig_rabbit(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float hop = fabsf(sinf(ph)) * 0.06f * sp;
  n = push(out, n, max, f, 0, 0.24f + hop, 0.0f, 0.13f, 0.12f, 0.17f, TL_RABBIT_TAN);
  n = push(out, n, max, f, 0, 0.34f + hop, -0.16f, 0.095f, 0.085f, 0.085f, TL_RABBIT_TAN);
  n = push(out, n, max, f, 0, 0.30f + hop, -0.245f, 0.045f, 0.035f, 0.04f, TL_RABBIT_CREAM);
  n = push_eyes(out, n, max, f, false, pitch, -0.245f, 0.372f + hop, 0.021f, 0.052f, 0.012f);
  float ear_sw = sinf(ph * 0.7f) * 0.02f;
  n = push(out, n, max, f, 0.045f + ear_sw, 0.52f + hop, -0.14f, 0.028f, 0.11f, 0.015f, TL_RABBIT_TAN);
  n = push(out, n, max, f, -0.045f + ear_sw, 0.52f + hop, -0.14f, 0.028f, 0.11f, 0.015f, TL_RABBIT_TAN);
  n = push(out, n, max, f, 0.045f + ear_sw, 0.51f + hop, -0.152f, 0.016f, 0.085f, 0.005f, TL_EAR_INNER);
  n = push(out, n, max, f, -0.045f + ear_sw, 0.51f + hop, -0.152f, 0.016f, 0.085f, 0.005f, TL_EAR_INNER);
  n = push(out, n, max, f, 0, 0.18f, 0.16f, 0.05f, 0.05f, 0.05f, TL_RABBIT_CREAM); /* tail puff */
  float lo = leg_off(ph * 2.0f, 0, sp, 0.05f);
  n = push(out, n, max, f, 0.075f, 0.07f, 0.09f + lo, 0.045f, 0.07f, 0.07f, TL_RABBIT_TAN);
  n = push(out, n, max, f, -0.075f, 0.07f, 0.09f + lo, 0.045f, 0.07f, 0.07f, TL_RABBIT_TAN);
  n = push(out, n, max, f, 0.06f, 0.06f, -0.10f - lo, 0.032f, 0.06f, 0.04f, TL_RABBIT_CREAM);
  n = push(out, n, max, f, -0.06f, 0.06f, -0.10f - lo, 0.032f, 0.06f, 0.04f, TL_RABBIT_CREAM);
  return n;
}

static int rig_chicken(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float bob = sinf(ph * 2.0f) * 0.02f * (0.4f + sp);
  n = push(out, n, max, f, 0, 0.26f + bob, 0.0f, 0.115f, 0.125f, 0.15f, TL_CHICK_WHITE);
  n = push(out, n, max, f, 0, 0.36f + bob, -0.14f, 0.085f, 0.085f, 0.09f, TL_CHICK_WHITE);
  n = push(out, n, max, f, 0, 0.46f + bob, -0.14f, 0.05f, 0.035f, 0.03f, TL_CHICK_COMB);
  n = push(out, n, max, f, 0, 0.35f + bob, -0.245f, 0.035f, 0.025f, 0.045f, TL_CHICK_BEAK);
  n = push_eyes(out, n, max, f, false, pitch, -0.23f, 0.395f + bob, 0.02f, 0.055f, 0.010f);
  float flap = sinf(ph * 3.0f) * 0.06f * sp;
  n = push(out, n, max, f, 0.115f, 0.28f + bob + flap, 0.0f, 0.02f, 0.075f, 0.11f, TL_CHICK_WHITE);
  n = push(out, n, max, f, -0.115f, 0.28f + bob - flap, 0.0f, 0.02f, 0.075f, 0.11f, TL_CHICK_WHITE);
  n = push(out, n, max, f, 0, 0.40f, 0.15f, 0.03f, 0.06f, 0.05f, TL_CHICK_WHITE); /* tail feathers */
  float lo = leg_off(ph * 2.0f, 0, sp, 0.05f);
  n = push(out, n, max, f, 0.045f, 0.06f, 0.0f + lo, 0.018f, 0.06f, 0.018f, TL_CHICK_BEAK);
  n = push(out, n, max, f, -0.045f, 0.06f, 0.0f - lo, 0.018f, 0.06f, 0.018f, TL_CHICK_BEAK);
  return n;
}

static int rig_deer(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  /* Slimmer barrel, a real neck up to the head, and antlers with a brow tine
   * so the silhouette reads as a deer instead of a table with legs. */
  n = push(out, n, max, f, 0, 0.80f, 0.0f, 0.15f, 0.15f, 0.34f, TL_DEER_BROWN);
  n = push(out, n, max, f, 0, 0.70f, 0.02f, 0.12f, 0.06f, 0.28f, TL_DEER_CREAM);
  n = push(out, n, max, f, 0, 0.94f, -0.26f, 0.055f, 0.11f, 0.06f, TL_DEER_BROWN);
  n = push(out, n, max, f, 0, 1.08f, -0.34f, 0.075f, 0.085f, 0.11f, TL_DEER_BROWN);
  n = push(out, n, max, f, 0, 1.04f, -0.46f, 0.045f, 0.04f, 0.06f, TL_DEER_CREAM);
  n = push_eyes(out, n, max, f, false, pitch, -0.45f, 1.10f, 0.02f, 0.055f, 0.012f);
  n = push(out, n, max, f, 0.07f, 1.18f, -0.30f, 0.035f, 0.05f, 0.015f, TL_DEER_BROWN);
  n = push(out, n, max, f, -0.07f, 1.18f, -0.30f, 0.035f, 0.05f, 0.015f, TL_DEER_BROWN);
  n = push(out, n, max, f, 0.05f, 1.28f, -0.30f, 0.012f, 0.07f, 0.012f, TL_DEER_CREAM);
  n = push(out, n, max, f, -0.05f, 1.28f, -0.30f, 0.012f, 0.07f, 0.012f, TL_DEER_CREAM);
  n = push(out, n, max, f, 0.09f, 1.30f, -0.30f, 0.012f, 0.04f, 0.012f, TL_DEER_CREAM);
  n = push(out, n, max, f, -0.09f, 1.30f, -0.30f, 0.012f, 0.04f, 0.012f, TL_DEER_CREAM);
  n = push(out, n, max, f, 0, 0.86f, 0.36f, 0.03f, 0.05f, 0.03f, TL_DEER_CREAM);
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.10f : -0.10f;
    float z = (i < 2) ? -0.24f : 0.26f;
    float off = leg_off(ph * 1.7f, (i == 0 || i == 3) ? 0 : 2, sp, 0.14f);
    n = push(out, n, max, f, sx, 0.40f, z + off, 0.04f, 0.30f, 0.045f, TL_DEER_BROWN);
    n = push(out, n, max, f, sx, 0.06f, z + off * 1.1f, 0.045f, 0.06f, 0.05f, TL_DEER_HOOF);
  }
  (void)pitch;
  return n;
}

static int rig_boar(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  n = push(out, n, max, f, 0, 0.44f, 0.02f, 0.16f, 0.15f, 0.28f, TL_BOAR_BROWN);
  n = push(out, n, max, f, 0, 0.56f, -0.12f, 0.13f, 0.07f, 0.12f, TL_BOAR_BROWN); /* shoulder hump */
  n = push_h(out, n, max, f, pitch, 0, 0.50f, -0.32f, 0.12f, 0.11f, 0.11f, TL_BOAR_BROWN);
  n = push_h(out, n, max, f, pitch, 0, 0.45f, -0.45f, 0.055f, 0.045f, 0.05f, TL_FUR_DARK);
  n = push_h(out, n, max, f, pitch, 0.05f, 0.42f, -0.47f, 0.012f, 0.03f, 0.012f, TL_TAIL_TIP);
  n = push_h(out, n, max, f, pitch, -0.05f, 0.42f, -0.47f, 0.012f, 0.03f, 0.012f, TL_TAIL_TIP);
  n = push_eyes(out, n, max, f, true, pitch, -0.43f, 0.55f, 0.02f, 0.055f, 0.015f);
  n = push_h(out, n, max, f, pitch, 0.08f, 0.62f, -0.30f, 0.03f, 0.045f, 0.012f, TL_BOAR_BROWN);
  n = push_h(out, n, max, f, pitch, -0.08f, 0.62f, -0.30f, 0.03f, 0.045f, 0.012f, TL_BOAR_BROWN);
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.09f : -0.09f;
    float z = (i < 2) ? -0.18f : 0.22f;
    float off = leg_off(ph * 1.8f, (i == 0 || i == 3) ? 0 : 2, sp, 0.10f);
    n = push(out, n, max, f, sx, 0.16f, z + off, 0.04f, 0.16f, 0.045f, TL_BOAR_BROWN);
    n = push(out, n, max, f, sx, 0.035f, z + off * 1.2f, 0.042f, 0.035f, 0.05f, TL_FUR_DARK);
  }
  n = push(out, n, max, f, 0, 0.50f, 0.30f, 0.02f, 0.02f, 0.05f, TL_BOAR_BROWN);
  return n;
}

static int rig_wolf(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float sway = sinf(ph * 0.5f) * 0.035f * (0.3f + sp);
  n = push(out, n, max, f, 0, 0.46f, 0.02f, 0.15f, 0.14f, 0.30f, TL_WOLF_GRAY);
  n = push(out, n, max, f, 0, 0.36f, 0.00f, 0.12f, 0.05f, 0.26f, TL_WOLF_CREAM);
  n = push_h(out, n, max, f, pitch, 0, 0.62f, -0.32f, 0.11f, 0.10f, 0.11f, TL_WOLF_GRAY);
  n = push_h(out, n, max, f, pitch, 0, 0.58f, -0.46f, 0.045f, 0.04f, 0.07f, TL_WOLF_CREAM);
  n = push_h(out, n, max, f, pitch, 0, 0.59f, -0.53f, 0.02f, 0.016f, 0.018f, TL_FUR_BLACK);
  n = push_eyes(out, n, max, f, true, pitch, -0.43f, 0.66f, 0.024f, 0.06f, 0.015f);
  n = push_h(out, n, max, f, pitch, 0.07f, 0.74f, -0.30f, 0.03f, 0.05f, 0.012f, TL_WOLF_GRAY);
  n = push_h(out, n, max, f, pitch, -0.07f, 0.74f, -0.30f, 0.03f, 0.05f, 0.012f, TL_WOLF_GRAY);
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.10f : -0.10f;
    float z = (i < 2) ? -0.20f : 0.24f;
    float off = leg_off(ph * 1.9f, (i == 0 || i == 3) ? 0 : 2, sp, 0.11f);
    float lift = fox_maxf(0.0f, cosf(ph * 1.9f + ((i == 0 || i == 3) ? 0.0f : 3.1415926f))) * 0.05f * sp;
    n = push(out, n, max, f, sx, 0.20f + lift * 0.5f, z + off, 0.04f, 0.20f, 0.045f, TL_WOLF_GRAY);
    n = push(out, n, max, f, sx, 0.04f + lift, z + off * 1.2f, 0.042f, 0.04f, 0.05f, TL_FUR_BLACK);
  }
  /* tail: three tapering segments trailing back, pale tip like a real wolf */
  n = push(out, n, max, f, sway, 0.48f, 0.36f, 0.06f, 0.06f, 0.13f, TL_WOLF_GRAY);
  n = push(out, n, max, f, sway * 1.5f, 0.50f, 0.50f, 0.055f, 0.055f, 0.12f, TL_WOLF_GRAY);
  n = push(out, n, max, f, sway * 2.0f, 0.50f, 0.63f, 0.05f, 0.05f, 0.10f, TL_WOLF_CREAM);
  return n;
}

static int rig_duck(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float bob = sinf(ph * 2.0f) * 0.02f * (0.4f + sp);
  float flap = sinf(ph * 3.0f) * 0.05f * sp;
  n = push(out, n, max, f, 0, 0.24f + bob, 0.0f, 0.11f, 0.11f, 0.15f, TL_DUCK_BROWN);
  n = push(out, n, max, f, 0.11f, 0.26f + bob + flap, 0.0f, 0.02f, 0.07f, 0.10f, TL_DUCK_BROWN);
  n = push(out, n, max, f, -0.11f, 0.26f + bob - flap, 0.0f, 0.02f, 0.07f, 0.10f, TL_DUCK_BROWN);
  n = push(out, n, max, f, 0, 0.40f + bob, -0.13f, 0.07f, 0.08f, 0.075f, TL_DUCK_GREEN);
  n = push(out, n, max, f, 0, 0.38f + bob, -0.235f, 0.035f, 0.02f, 0.045f, TL_CHICK_BEAK);
  n = push_eyes(out, n, max, f, false, pitch, -0.21f, 0.43f + bob, 0.018f, 0.05f, 0.010f);
  n = push(out, n, max, f, 0, 0.32f + bob, 0.14f, 0.03f, 0.04f, 0.05f, TL_DUCK_BROWN);
  float lo = leg_off(ph * 2.0f, 0, sp, 0.05f);
  n = push(out, n, max, f, 0.045f, 0.07f, 0.0f + lo, 0.016f, 0.06f, 0.016f, TL_CHICK_BEAK);
  n = push(out, n, max, f, -0.045f, 0.07f, 0.0f - lo, 0.016f, 0.06f, 0.016f, TL_CHICK_BEAK);
  n = push(out, n, max, f, 0.045f, 0.015f, 0.02f + lo, 0.03f, 0.012f, 0.04f, TL_CHICK_BEAK);
  n = push(out, n, max, f, -0.045f, 0.015f, 0.02f - lo, 0.03f, 0.012f, 0.04f, TL_CHICK_BEAK);
  return n;
}

static int rig_eagle(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float flap = sinf(ph * 3.0f) * 0.09f * sp;
  n = push(out, n, max, f, 0, 0.34f, 0.0f, 0.13f, 0.13f, 0.20f, TL_EAGLE_BROWN);
  n = push(out, n, max, f, 0, 0.48f, -0.16f, 0.08f, 0.08f, 0.085f, TL_CHICK_WHITE);
  n = push(out, n, max, f, 0, 0.46f, -0.26f, 0.03f, 0.025f, 0.05f, TL_CHICK_BEAK);
  n = push_eyes(out, n, max, f, false, pitch, -0.24f, 0.51f, 0.018f, 0.05f, 0.010f);
  n = push(out, n, max, f, 0.14f, 0.36f + flap, 0.0f, 0.025f, 0.09f, 0.16f, TL_EAGLE_BROWN);
  n = push(out, n, max, f, -0.14f, 0.36f - flap, 0.0f, 0.025f, 0.09f, 0.16f, TL_EAGLE_BROWN);
  n = push(out, n, max, f, 0, 0.36f, 0.20f, 0.05f, 0.02f, 0.08f, TL_CHICK_WHITE);
  float lo = leg_off(ph * 2.0f, 0, sp, 0.04f);
  n = push(out, n, max, f, 0.05f, 0.12f, 0.0f + lo, 0.015f, 0.10f, 0.015f, TL_CHICK_BEAK);
  n = push(out, n, max, f, -0.05f, 0.12f, 0.0f - lo, 0.015f, 0.10f, 0.015f, TL_CHICK_BEAK);
  return n;
}

static int rig_fish(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float sway = sinf(ph * 4.0f) * 0.06f * (0.3f + sp);
  n = push(out, n, max, f, 0, 0.18f, 0.0f, 0.06f, 0.08f, 0.16f, TL_FISH_BLUE);
  n = push(out, n, max, f, 0, 0.28f, 0.02f, 0.012f, 0.04f, 0.07f, TL_BLUE);
  n = push(out, n, max, f, 0.07f, 0.16f, 0.02f, 0.04f, 0.012f, 0.04f, TL_BLUE);
  n = push(out, n, max, f, -0.07f, 0.16f, 0.02f, 0.04f, 0.012f, 0.04f, TL_BLUE);
  n = push(out, n, max, f, sway, 0.18f, 0.20f, 0.015f, 0.07f, 0.05f, TL_FISH_BLUE);
  n = push_eyes(out, n, max, f, false, pitch, -0.16f, 0.20f, 0.016f, 0.04f, 0.010f);
  (void)pitch;
  return n;
}

static int rig_turtle(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  n = push(out, n, max, f, 0, 0.20f, 0.0f, 0.16f, 0.10f, 0.18f, TL_TURTLE_SHELL);
  n = push(out, n, max, f, 0, 0.13f, 0.0f, 0.15f, 0.04f, 0.17f, TL_RABBIT_TAN);
  n = push_h(out, n, max, f, pitch, 0, 0.20f, -0.22f, 0.06f, 0.055f, 0.07f, TL_RABBIT_TAN);
  n = push_eyes(out, n, max, f, true, pitch, -0.29f, 0.22f, 0.015f, 0.035f, 0.010f);
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.11f : -0.11f;
    float z = (i < 2) ? -0.10f : 0.11f;
    float off = leg_off(ph * 1.6f, (i == 0 || i == 3) ? 0 : 2, sp, 0.06f);
    n = push(out, n, max, f, sx, 0.06f, z + off, 0.045f, 0.06f, 0.05f, TL_RABBIT_TAN);
  }
  n = push(out, n, max, f, 0, 0.16f, 0.19f, 0.02f, 0.02f, 0.04f, TL_RABBIT_TAN);
  return n;
}

static int rig_panda(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  /* A longer barrel than a cub: the body runs from shoulder to hip so the
   * panda reads as a small bear, not a ball with a head on it. */
  n = push(out, n, max, f, 0, 0.34f, 0.02f, 0.16f, 0.15f, 0.27f, TL_CHICK_WHITE);
  n = push(out, n, max, f, 0, 0.40f, -0.14f, 0.165f, 0.08f, 0.12f, TL_FUR_BLACK);
  n = push_h(out, n, max, f, pitch, 0, 0.52f, -0.30f, 0.12f, 0.11f, 0.11f, TL_CHICK_WHITE);
  n = push_h(out, n, max, f, pitch, 0.05f, 0.54f, -0.40f, 0.035f, 0.045f, 0.012f, TL_FUR_BLACK);
  n = push_h(out, n, max, f, pitch, -0.05f, 0.54f, -0.40f, 0.035f, 0.045f, 0.012f, TL_FUR_BLACK);
  n = push_eyes(out, n, max, f, true, pitch, -0.41f, 0.545f, 0.02f, 0.05f, 0.03f);
  n = push_h(out, n, max, f, pitch, 0, 0.50f, -0.42f, 0.025f, 0.02f, 0.015f, TL_FUR_BLACK);
  n = push_h(out, n, max, f, pitch, 0.09f, 0.62f, -0.28f, 0.045f, 0.045f, 0.02f, TL_FUR_BLACK);
  n = push_h(out, n, max, f, pitch, -0.09f, 0.62f, -0.28f, 0.045f, 0.045f, 0.02f, TL_FUR_BLACK);
  n = push(out, n, max, f, 0.16f, 0.30f, -0.10f, 0.05f, 0.10f, 0.06f, TL_FUR_BLACK);
  n = push(out, n, max, f, -0.16f, 0.30f, -0.10f, 0.05f, 0.10f, 0.06f, TL_FUR_BLACK);
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.09f : -0.09f;
    float z = (i < 2) ? -0.14f : 0.20f;
    float off = leg_off(ph * 1.6f, (i == 0 || i == 3) ? 0 : 2, sp, 0.08f);
    n = push(out, n, max, f, sx, 0.12f, z + off, 0.055f, 0.12f, 0.06f, TL_FUR_BLACK);
  }
  n = push(out, n, max, f, 0, 0.30f, 0.30f, 0.05f, 0.05f, 0.04f, TL_CHICK_WHITE);
  return n;
}

static int rig_axolotl(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch) {
  int n = 0;
  float sway = sinf(ph * 3.0f) * 0.05f * (0.3f + sp);
  n = push(out, n, max, f, 0, 0.16f, 0.02f, 0.08f, 0.07f, 0.16f, TL_AXO_PINK);
  n = push(out, n, max, f, 0, 0.18f, -0.18f, 0.09f, 0.07f, 0.08f, TL_AXO_PINK);
  n = push_eyes(out, n, max, f, false, pitch, -0.26f, 0.21f, 0.016f, 0.045f, 0.012f);
  n = push(out, n, max, f, 0.10f, 0.26f, -0.15f, 0.012f, 0.05f, 0.012f, TL_RED_ORANGE);
  n = push(out, n, max, f, -0.10f, 0.26f, -0.15f, 0.012f, 0.05f, 0.012f, TL_RED_ORANGE);
  n = push(out, n, max, f, 0.11f, 0.20f, -0.19f, 0.012f, 0.045f, 0.012f, TL_RED_ORANGE);
  n = push(out, n, max, f, -0.11f, 0.20f, -0.19f, 0.012f, 0.045f, 0.012f, TL_RED_ORANGE);
  n = push(out, n, max, f, sway, 0.16f, 0.22f, 0.05f, 0.05f, 0.08f, TL_AXO_PINK);
  n = push(out, n, max, f, sway * 1.5f, 0.17f, 0.30f, 0.035f, 0.04f, 0.05f, TL_AXO_PINK);
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.07f : -0.07f;
    float z = (i < 2) ? -0.08f : 0.10f;
    float off = leg_off(ph * 2.2f, (i == 0 || i == 3) ? 0 : 2, sp, 0.04f);
    n = push(out, n, max, f, sx, 0.06f, z + off, 0.03f, 0.05f, 0.03f, TL_AXO_PINK);
  }
  return n;
}

/* Tiger and white tiger share one big-cat rig; the coat tile picks the colour.
 * Long body, short rounded head and a tail that sweeps back and slightly up,
 * so the silhouette reads as a cat rather than a stubby cub. */
static int rig_tiger(BoxInst *out, int max, const RigFrame *f, float ph, float sp, float pitch,
                     int coat) {
  int n = 0;
  float sway = sinf(ph * 0.5f) * 0.04f * (0.3f + sp);
  n = push(out, n, max, f, 0, 0.46f, 0.02f, 0.155f, 0.14f, 0.34f, coat);
  n = push(out, n, max, f, 0, 0.37f, 0.00f, 0.12f, 0.05f, 0.30f, TL_FUR_CREAM);
  /* head group */
  n = push_h(out, n, max, f, pitch, 0, 0.60f, -0.34f, 0.115f, 0.105f, 0.105f, coat);
  n = push_h(out, n, max, f, pitch, 0, 0.56f, -0.47f, 0.05f, 0.042f, 0.07f, TL_FUR_CREAM);
  n = push_h(out, n, max, f, pitch, 0, 0.575f, -0.545f, 0.02f, 0.016f, 0.018f, TL_FUR_BLACK);
  n = push_eyes(out, n, max, f, true, pitch, -0.445f, 0.635f, 0.024f, 0.058f, 0.02f);
  n = push_h(out, n, max, f, pitch, 0.075f, 0.72f, -0.30f, 0.035f, 0.045f, 0.014f, coat);
  n = push_h(out, n, max, f, pitch, -0.075f, 0.72f, -0.30f, 0.035f, 0.045f, 0.014f, coat);
  n = push_h(out, n, max, f, pitch, 0.075f, 0.715f, -0.315f, 0.02f, 0.028f, 0.005f, TL_EAR_INNER);
  n = push_h(out, n, max, f, pitch, -0.075f, 0.715f, -0.315f, 0.02f, 0.028f, 0.005f, TL_EAR_INNER);
  /* legs with dark paws */
  for (int i = 0; i < 4; ++i) {
    float sx = (i & 1) ? 0.105f : -0.105f;
    float z = (i < 2) ? -0.20f : 0.26f;
    float off = leg_off(ph * 2.2f, (i == 0 || i == 3) ? 0 : 2, sp, 0.05f);
    n = push(out, n, max, f, sx, 0.19f, z + off, 0.045f, 0.19f, 0.05f, coat);
    n = push(out, n, max, f, sx, 0.045f, z + off, 0.048f, 0.045f, 0.055f, TL_FUR_DARK);
  }
  /* tail: three tapering segments sweeping back and up */
  n = push(out, n, max, f, sway, 0.52f, 0.40f, 0.05f, 0.05f, 0.12f, coat);
  n = push(out, n, max, f, sway * 1.6f, 0.58f, 0.55f, 0.045f, 0.045f, 0.11f, coat);
  n = push(out, n, max, f, sway * 2.2f, 0.66f, 0.69f, 0.04f, 0.04f, 0.10f, coat);
  n = push(out, n, max, f, sway * 2.6f, 0.72f, 0.80f, 0.035f, 0.035f, 0.06f, TL_FUR_BLACK);
  return n;
}

int rig_animal(BoxInst *out, int max, Species s, vec3 pos, float yaw, float ph, float sp,
               float head_pitch, float scale) {
  RigFrame f;
  rf(&f, pos, yaw, scale);
  float speed01 = fox_clampf(sp, 0.0f, 1.0f);
  switch (s) {
    case SPECIES_RABBIT: return rig_rabbit(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_CHICKEN: return rig_chicken(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_DEER: return rig_deer(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_FOX: return rig_fox(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_BOAR: return rig_boar(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_WOLF: return rig_wolf(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_DUCK: return rig_duck(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_EAGLE: return rig_eagle(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_FISH: return rig_fish(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_TURTLE: return rig_turtle(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_PANDA: return rig_panda(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_AXOLOTL: return rig_axolotl(out, max, &f, ph, speed01, head_pitch);
    case SPECIES_TIGER: return rig_tiger(out, max, &f, ph, speed01, head_pitch, TL_TIGER_COAT);
    case SPECIES_WHITE_TIGER: return rig_tiger(out, max, &f, ph, speed01, head_pitch, TL_WTIGER_COAT);
    default: return 0;
  }
}

bool species_playable(Species s) {
  /* Fish and eagle only make sense as wildlife; the player picker skips them. */
  return s != SPECIES_FISH && s != SPECIES_EAGLE;
}
