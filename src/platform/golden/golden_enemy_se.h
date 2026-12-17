#ifndef P4_GOLDEN_ENEMY_SE_H
#define P4_GOLDEN_ENEMY_SE_H
/* Golden's enemy sound effects as the PS2 model sound bank (docs/golden_mode/audio.md, "Enemy model sounds").
 *
 * Golden's model pack (model/pack/emNNN.pac) carries `emNNN.se`, a CRI ACB with the model's sounds (cues named by family: <x>attack, <x>magic, <x>move, growl, ...)
 * and its HCA waves. The PS2 battle code, which the port runs, decides WHEN a model sound plays: it starts one of the two sequences of the model's sound bank (the
 * disc's emNNN.sq has exactly two per enemy: 0 = the attack voice, 1 = the magic voice). This module only fills the bank: it decodes the cue waves, encodes them as
 * SPU ADPCM (.bd), and writes the sound header (.hd) and the two sequences (.sq) in the Sony SCEI shapes the port's SE modules read (src/platform/sound/hd_bank.h),
 * each sequence playing the notes of the Golden cue bound to that slot with the cue's own start times. */
#include <stddef.h>
#include <stdint.h>

typedef struct P4GoldenEnemySeBank {
    uint8_t *hd, *bd, *sq;           /* malloc'd; the caller frees them */
    size_t hd_size, bd_size, sq_size;
    unsigned cues_bound;             /* Golden cues that now play in a sequence slot */
} P4GoldenEnemySeBank;

/* The sequence slot (0 or 1) the PS2 battle code requests for the Golden cue `cue_name` of model `model` ("em0df"), or -1 when the cue stays unbound. `cue_order` is the cue's
 * position among the bank's cues and `cue_count` their number (used only for a name no family rule knows). Plain data and rules, no audio. */
int p4_golden_enemy_se_slot(const char *model, const char *cue_name, unsigned cue_order, unsigned cue_count);

/* Boss cue sheets name their cues after the PS2 animation ids: two hex digits, '_', a variant (a letter "04_a" or two digits "04_00"). 1 and the id / variant number for such a name. A boss bank
 * has one sequence per such cue in (animation id, variant) order; `p4_golden_enemy_se_anim_sequences` gives, for a model whose bank was built that way ("em100", any case) and a PS2
 * animation id, the number of sequences bound to it and the index of the first (0 for a model without a boss bank or an id it has no cue for). Registered when the bank is built. */
int p4_golden_enemy_se_boss_cue(const char *cue_name, unsigned *animation, unsigned *variant);
unsigned p4_golden_enemy_se_anim_sequences(const char *model, unsigned animation, unsigned *first);

/* `member` is the model pack's `.se` member as stored (a one-member PAK around the ACB: the ACB size at +36, the ACB at +40). 0 and a bank, 1 when the model has no playable
 * cue (the caller keeps the empty bank), -1 with a reason. `user_key` is the private HCA key setting when the waves are keyed (0 when there is none). */
int p4_golden_enemy_se_build(const uint8_t *member, size_t size, const char *model, uint64_t user_key, P4GoldenEnemySeBank *out, char *reason, size_t capacity);
void p4_golden_enemy_se_free(P4GoldenEnemySeBank *bank);

/* SPU ADPCM encoder (mono): `samples` 16-bit PCM -> 16-byte blocks, the last data block flagged end (1) and followed by the PS2 tools' loop-end padding block (7). Returns
 * the byte count written to `out` (capacity must be at least p4_golden_vag_size(samples)). */
size_t p4_golden_vag_size(size_t samples);
size_t p4_golden_vag_encode(const int16_t *pcm, size_t samples, uint8_t *out);

/* The builder the loader registers with p4_golden_ps2_packs_set_se_builder: reads the private HCA key setting and builds the bank (see p4_golden_enemy_se_build). */
int p4_golden_enemy_se_pac(const uint8_t *member, size_t size, const char *model, uint8_t **hd, size_t *hd_size, uint8_t **bd, size_t *bd_size, uint8_t **sq, size_t *sq_size, char *reason, size_t capacity);
#endif
