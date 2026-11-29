/* Golden model loader integration. No serialized host ownership or PS2 fallback. */
#ifndef P4PC_GOLDEN_MODEL_GAME_H
#define P4PC_GOLDEN_MODEL_GAME_H
#include <stddef.h>
#include <stdint.h>
/* A producer captures these inputs before requesting a model. Absent inputs
 * are not zero/default selectors; M11m owns their live costume/calendar state. */
typedef struct P4GoldenModelSelectors {
    unsigned character_ready;
    uint16_t costume;
    unsigned hero_special;
    uint32_t npc_f0, npc_f1, npc_context;
    unsigned npc_has_f0, npc_has_f1, npc_has_context;
} P4GoldenModelSelectors;
int p4_golden_game_models_active(void);
int p4_golden_game_model_name(uint32_t type, uint16_t id,
    const P4GoldenModelSelectors *selectors, const uint8_t *npc_definition,
    size_t npc_size, int packed, char *out, size_t capacity, char *error, size_t error_capacity);
/* Translated registered name/path callbacks use the real Golden namespace.
 * Errors terminate admission rather than exposing an old/default filename. */
int p4_golden_game_model_path(uint32_t type, uint16_t id, int packed, char *out);
void p4_golden_game_model_begin(void *model, const char *path);
int p4_golden_game_model_poll(void *model);
void p4_golden_game_model_copy(void *source, void *destination);
void p4_golden_game_model_release(void *model);
void p4_golden_game_model_memory_refuse(void);
void p4_golden_game_model_animation_refuse(void *model);
void p4_golden_game_model_attachment_refuse(void *model);
#endif
