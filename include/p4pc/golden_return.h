#ifndef P4PC_GOLDEN_RETURN_H
#define P4PC_GOLDEN_RETURN_H
#include <stdint.h>
/* Golden's dungeon return (Goho-M, a Persona's Traesto, the Sacred Branch): the flag handshake around the camp trigger.
 * docs/golden_mode/specs/re/dungeon-return-golden-vs-ps2.md. Guest-flag accessors only; PS2 mode never calls these. */
void p4_golden_item_native_return_commit(int16_t item);
void p4_golden_skill_native_return_commit(int16_t caster, int32_t hp_cost, int32_t sp_cost);
void p4_golden_return_field_left(void);
int p4_golden_step_is_return_boundary(int32_t step);
#endif
