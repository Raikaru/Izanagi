/* The difficulty hooks the decomp-unit overrides call (overrides/00235520, 00243950, 002439c0, 00193260, 001b4630). Deliberately minimal and free of pointer parameters and foreign
 * typedefs: an override's includes are part of the unit the mirror rewriter counts (config/port64*_census.txt), so everything else lives in golden_difficulty_native.h, which the
 * port's own sources include. See golden_difficulty_native.h for what each does. */
#ifndef P4PC_GOLDEN_DIFFICULTY_HOOK_H
#define P4PC_GOLDEN_DIFFICULTY_HOOK_H
int p4_golden_difficulty_active(void);
float p4_golden_difficulty_native_damage(int enemy_source);
unsigned int p4_golden_difficulty_native_exp(unsigned int base);
unsigned int p4_golden_difficulty_native_money(unsigned int base);
int p4_golden_difficulty_native_battle_retry(void);
void p4_golden_difficulty_trace_hit(int enemy_source, int base, float attack, float defense, float status, float passive, int work, int damage);
/* The revival prompt bank in guest memory (golden_battle_text.h), 0 when unavailable. */
unsigned int p4_golden_revival_bank_guest(void);
#endif
