#ifndef P4PC_GOLDEN_MESSAGE_NATIVE_H
#define P4PC_GOLDEN_MESSAGE_NATIVE_H
#include <stdint.h>
/* Scalar/borrowed-guest-buffer manager seams. PS2 returns before inspecting
 * input. A valid zero-page dialog or D6 help skip returns zero (no draw).
 * Unresolved controls and Q0/T0 bindings use the existing fatal refusal path
 * with the selected message ID; they never enter the PS2 font interpreter. */
int p4_golden_message_native_require(const void *record, int32_t message_id,
    const char *consumer);
/* Current-row consumers carry a dialog pointer rather than an index. Resolve
 * it only against the bounded native directory (aliases use the first ID). */
int p4_golden_message_native_row_require(const void *record, const void *dialog,
    const char *consumer);
/* No native bank/selector binding is admitted for this consumer yet. Q0
 * refuses before legacy selection or authored PS2 streams; UINT32_MAX in
 * the diagnostic denotes an unbound message, not a guessed record ID. */
void p4_golden_message_native_unbound_require(const char *consumer);
/* D6(a): map port skill IDs back to the native help bank. -1 is an actual
 * out-of-bank no-draw; callers must not ask the manager for that record. */
int32_t p4_golden_skill_help_index(uint32_t port_skill, uint32_t dialog_count);
/* Raw native names/strings have no BMD record ID. Until T0's font/style
 * binding is specified, they must not enter the 32x32 PS2 glyph cache. */
void p4_golden_font_native_require(const char *consumer);
/* True once the PS2-shaped adapter font has been served (set by the golden_to_ps2_fnt converter, golden_ps2_packs.c). */
int p4_golden_font_adapter_bound(void);
#endif
