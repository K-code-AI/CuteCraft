/* CuteCraft - the save file.
 *
 * One binary file per saved world, in a saves directory next to
 * cutecraft.cfg, named after the world and carrying a .sav extension. The
 * format is fixed-layout little-endian: an 8-byte "CCSV" magic and version,
 * a CRC32 over everything behind it, then the world header (preset, seed,
 * footprint, name, time of day, player pose, hotbar of block ids) and one
 * 7-byte entry per edited voxel (i16 x, i16 y, i16 z, u8 block id).
 *
 * Only what the player changed is stored; the terrain itself comes from the
 * preset and seed, so a long building session stays small and the file
 * survives a chunk being unloaded and re-generated later. Block ids are
 * numeric, so a rename can never orphan a save the way text names could.
 * There is no backward compatibility: an older or foreign file is rejected
 * with a message instead of half-loaded.
 */
#ifndef FOX_SAVE_H
#define FOX_SAVE_H

#include <stdbool.h>
#include <stddef.h>

#include "game.h"

typedef struct SaveGame SaveGame; /* opaque; allocated by save_read_path */

/* One entry of the saved-worlds list: the world's display name and the file
 * it lives in. The list is newest first, so the head is what CONTINUE LAST
 * PLAYED would load. */
typedef struct {
  char name[24];
  char path[SAVE_PATH_MAX];
  long mtime;
} SaveInfo;

/* Most entries save_list will hand back. */
#define SAVE_LIST_MAX 16

/* Path of the newest save (the saves directory). False when there is no save
 * at all. */
bool save_last_path(char *out, int out_len);

/* Fills out with up to max saves, newest first; returns how many. */
int save_list(SaveInfo *out, int max);

/* The header of one specific save: enough to rebuild the world and offer
 * CONTINUE with the right preset, seed and custom footprint. Returns false
 * with a message when the file is missing, corrupt or from another version. */
bool save_peek_path(const char *path, WorldPreset *preset_out, uint32_t *seed_out,
                    int *sx_out, int *sz_out, char *name_out, int name_len, char *msg,
                    int msg_len);

/* Reads only the header of the newest save. Returns false with a message when
 * there is no usable save. */
bool save_peek(WorldPreset *preset_out, uint32_t *seed_out, int *sx_out, int *sz_out,
               char *name_out, int name_len, char *msg, int msg_len);

/* True when a readable save exists. */
bool save_exists(void);

/* Reads a whole save file into a freshly allocated SaveGame, or returns NULL
 * with a message in msg. Release it with save_release. */
SaveGame *save_read_path(const char *path, char *msg, int msg_len);

/* Header fields of a loaded save, for rebuilding the world before applying
 * the rest. */
void save_meta(const SaveGame *s, WorldPreset *preset, uint32_t *seed, int *sx, int *sz);

/* Write g out atomically (temp file in the same directory, then rename). Fills
 * msg with what happened either way; never crashes on a full or missing disk. */
bool save_write(Game *g, char *msg, int msg_len);

/* Put a loaded game onto an existing Game: edits into the world log, player and
 * hotbar onto the player. The caller must hold world_edits_suppress(true) across
 * load+apply and start chunk streaming only afterwards, so no terrain is ever
 * generated before the saved edits exist in the log. */
void save_apply(Game *g, const SaveGame *out);

void save_release(SaveGame *sg);

#endif /* FOX_SAVE_H */