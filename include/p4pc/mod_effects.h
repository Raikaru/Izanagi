#ifndef P4PC_MOD_EFFECTS_H
#define P4PC_MOD_EFFECTS_H
/* Model effects ([resource-effect owner:key], docs/modding/models.md "Model effects"): an effect block (an EPL, the
 * engine's particle-effect format) attached to a disc model, the way an RMD file's own 0xF0F000E0 chunk is.
 *
 * Early CPU preparation resolves each declaration's source (a retail model's effect block on the user's own disc, or
 * a file the package ships), applies its parameter patches and validates the result; the runtime phase freezes a
 * table keyed by the disc key of the model each one targets. The model loader (mdlReadAuxChunks,
 * overrides/0047b0c0.c) asks the table only when it is nonempty; with no declaration every model takes the retail
 * path untouched. Nothing from the disc is stored in the package or in any cache. */
#include <stddef.h>
#include <stdint.h>
#include "p4pc/packages.h"

#define P4_RESOURCES_EFFECTS_HANDLER "game-resources.effects"
extern const P4PackageHandler p4_resources_effects_boot_provider;

/* 1 once a frozen table with at least one effect exists; 0 otherwise (a single load). */
int p4_model_effects_active(void);
/* The effect for canonical disc key `key` (case-insensitive), or 0 with nothing found: its EPL bytes (host memory
 * owned by the table), length, the attach ids first..last and the chunk flags, and the "owner:key" and providing
 * package id for messages. */
int p4_model_effect_find(const char *key, const uint8_t **bytes, uint32_t *length, uint16_t *first, uint16_t *last,
                         uint32_t *flags, const char **name, const char **provider);

/* Model loader seam, called from p4_model_override_for_model as the loader starts reading `model`'s file (disc key
 * `key`, from p4_model_file_key) and before any of its chunks: when a declaration targets that file and the model has
 * no effect list yet, the effect joins a new list the way the file's own model-level 0xF0F000E0 chunk would, which
 * the retail clone, update and draw paths already carry. Game thread only. */
void p4_model_effect_attach(const void *model, const char *key);

/* Game/context thread only, after the core has quiesced model users. Releases the table. */
void p4_model_effects_session_end(void);
#endif
