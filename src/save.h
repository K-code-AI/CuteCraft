/* CuteCraft - the save file.
 *
 * One human-readable text file per saved world, in a saves directory next to
 * cutecraft.cfg, named after the world (an old single cutecraft-save.txt is
 * moved there on first run). The format:
 *
 *   cutecraft-save 1
 *   world = medium
 *   seed = 20231218
 *   name = Fox Hollow
 *   time = 0.342
 *   player = 64.500 24.000 64.500 -1.5708 -0.2094 0
 *   hotbar = GRASS DIRT PLANK LOG LEAVES STONE COBBLE SLATE SAND ORANGE TEAL VIOLET
 *   select = 0
 *   edit = 42 18 63 STONE
 *   ...
 *
 * Only what the player changed is stored. The terrain itself comes from the
 * preset and seed, so a long building session stays a few kilobytes and the
 * file survives a chunk being unloaded and re-generated later.
 */
#ifndef FOX_SAVE_H
#define FOX_SAVE_H

#include <stdbool.h>
#include <stddef.h>

#include "game.h"

typedef struct SaveGame SaveGame; /* opaque; allocated by the caller once */

/* One entry of the saved-worlds list: the world's display name and the file
 * it lives in. The list is newest first, so the head is what CONTINUE LAST
 * PLAYED would load. */
typedef struct {
  char name[24];
  char path[700];
  long mtime;
} SaveInfo;

/* Most entries save_list will hand back. */
#define SAVE_LIST_MAX 16

/* Size of the one allocation save_load needs. Fixed, so no growth per frame. */
size_t save_game_size(void);

/* Path of the legacy single save file, kept for migration. */
void save_path(char *out, int out_len);

/* Moves a legacy cutecraft-save.txt into the saves directory under the name
 * in its header, so an old save shows up in Load World. Does nothing when
 * there is nothing to move; safe to call every boot. */
void save_migrate(void);

/* Path of the newest save (the saves directory, or the legacy file until it
 * is migrated). False when there is no save at all. */
bool save_last_path(char *out, int out_len);

/* Fills out with up to max saves, newest first; returns how many. */
int save_list(SaveInfo *out, int max);

/* The header and the whole file of one specific save. */
bool save_peek_path(const char *path, WorldPreset *preset_out, uint32_t *seed_out,
                    char *name_out, int name_len, char *msg, int msg_len);
bool save_load_path(SaveGame *out, const char *path, char *msg, int msg_len);

/* Reads only the header - enough for the title screen to offer CONTINUE with
 * the right preset. Returns false with a message when there is no usable save. */
bool save_peek(WorldPreset *preset_out, uint32_t *seed_out, char *name_out, int name_len,
               char *msg, int msg_len);

/* True when a readable save exists. */
bool save_exists(void);

/* Write g out atomically (temp file in the same directory, then rename). Fills
 * msg with what happened either way; never crashes on a full or missing disk. */
bool save_write(Game *g, char *msg, int msg_len);

/* Read the whole file into `out` (save_game_size bytes of storage). */
bool save_load(SaveGame *out, char *msg, int msg_len);

/* Put a loaded game onto an existing Game: edits into the world log, player and
 * hotbar onto the player. The caller must hold world_edits_suppress(true) across
 * load+apply and start chunk streaming only afterwards, so no terrain is ever
 * generated before the saved edits exist in the log. */
void save_apply(Game *g, const SaveGame *out);

#endif /* FOX_SAVE_H */
