/* Throwaway probe: does the herd obey the two new Settings rows? Built by hand
 * against the host objects, never by the Makefile:
 *   cc -O1 -g -Isrc tools/flecheck.c $(ls build/host/*.o | grep -v main.o) \
 *      -o build/flecheck $(pkg-config --cflags --libs sdl2 egl glesv2) -lm
 */
#include "animals.h"
#include "cfg.h"
#include "player.h"
#include "world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Walk the player two blocks from a chosen animal for a second and report whether
 * the animal decided to bolt. */
static bool bolts(Herd *h, World *w, Player *p, int policy, bool sneak) {
  int idx = -1;
  for (int i = 0; i < ANIMAL_POOL; ++i)
    if (h->list[i].active) {
      idx = i;
      break;
    }
  if (idx < 0) return false;

  h->flee_policy = (FleePolicy)policy;
  p->sneak = sneak;
  for (int f = 0; f < 90; ++f) {
    Animal *a = &h->list[idx];
    if (!a->active) break;
    p->pos.x = a->pos.x + 2.0f; /* close_now's radius is 5 blocks */
    p->pos.z = a->pos.z;
    herd_update(h, w, p, 1.0f / 60.0f);
  }
  return h->list[idx].active && h->list[idx].state == ASTATE_FLEE;
}

static int fill(Herd *h, World *w, Player *p, int limit) {
  h->limit = limit;
  for (int f = 0; f < 60 * 25; ++f) herd_update(h, w, p, 1.0f / 60.0f);
  return herd_live(h);
}

int main(void) {
  cfg_defaults(&cfg);
  World *w = calloc(1, sizeof(*w));
  if (!world_init(w, WP_MEDIUM, 20231218u)) {
    printf("world_init failed\n");
    return 1;
  }
  for (int tz = 0; tz < w->gz; ++tz)
    for (int tx = 0; tx < w->gx; ++tx) world_generate_chunk(w, tx, tz);

  Player p;
  player_init(&p, w);
  int bad = 0;

  /* --- how many --- */
  Herd h;
  herd_init(&h, w);
  int full = fill(&h, w, &p, ANIMAL_LIMIT_DEFAULT);
  printf("default limit %d -> %d live\n", ANIMAL_LIMIT_DEFAULT, full);
  bad += (full > ANIMAL_LIMIT_DEFAULT);

  herd_init(&h, w);
  int few = fill(&h, w, &p, 3);
  printf("limit 3 -> %d live\n", few);
  bad += (few != 3);

  herd_init(&h, w);
  int none = fill(&h, w, &p, 0);
  printf("limit 0 -> %d live\n", none);
  bad += (none != 0);

  /* Turning the knob down mid-game has to empty the field, not wait for wander. */
  int drop = herd_live(&h);
  h.limit = 1;
  for (int f = 0; f < 20; ++f) herd_update(&h, w, &p, 1.0f / 60.0f);
  printf("limit %d -> 1 released over %d live\n", drop, herd_live(&h));
  bad += (herd_live(&h) > 1);

  /* --- who bolts --- */
  herd_init(&h, w);
  fill(&h, w, &p, ANIMAL_LIMIT_DEFAULT);
  int cases[6][2] = {{FLEE_ALWAYS, 0}, {FLEE_ALWAYS, 1}, {FLEE_WHEN_STANDING, 0},
                     {FLEE_WHEN_STANDING, 1}, {FLEE_NEVER, 0},   {FLEE_NEVER, 1}};
  const char *want[6] = {"bolts", "bolts", "bolts", "stays", "stays", "stays"};
  printf("policy / player            expected  got\n");
  for (int i = 0; i < 6; ++i) {
    bool ran = bolts(&h, w, &p, cases[i][0], cases[i][1] != 0);
    const char *got = ran ? "bolts" : "stays";
    int ok = !strcmp(got, want[i]);
    printf("  %-10s %-18s %-9s %s%s\n", flee_name((FleePolicy)cases[i][0]),
           cases[i][1] ? "crouching" : "standing", want[i], got, ok ? "" : "   FAIL");
    bad += !ok;
    fill(&h, w, &p, ANIMAL_LIMIT_DEFAULT); /* let the scared one calm down */
  }

  printf(bad ? "\nHERD CHECK FAILED (%d)\n" : "\nall herd checks passed\n", bad);
  return bad ? 1 : 0;
}
