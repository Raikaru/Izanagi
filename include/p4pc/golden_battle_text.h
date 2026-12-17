/* Texts of Golden's battle that live in the executable, not in the data files (P4G.exe .xpdata): the revival prompt `BTL_REVIVAL_SEL` (P4G.exe 0x478D90 shows it when the party is
 * wiped and may be revived): a three-record bank, record 0 the Yes / No choice, record 1 "The <item> in your pocket began to emit a warm light. Use the <item>?", record 2 the
 * battle retry prompt shown instead when the difficulty's flag 4109 is set (0x478DB8). The PS2's own bank has the first two records only (272 bytes at 0x005F7000).
 *
 * The English bank is read from the player's own Steam P4G.exe: the whole file is hashed against the supported build (the same allowlist as the EXP tables), the bank is the 361 bytes
 * at .xpdata + 64192 and must hash to the pinned value. Nothing of it is shipped. */
#ifndef P4PC_GOLDEN_BATTLE_TEXT_H
#define P4PC_GOLDEN_BATTLE_TEXT_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P4_GOLDEN_REVIVAL_BANK_BYTES 361u
/* Checks a copy of the executable's .xpdata section and copies the bank out: 0, or -1 with `reason` (too short, the span does not hash to the supported bank). */
int p4_golden_revival_bank_from_section(const uint8_t *section, size_t size, uint8_t out[P4_GOLDEN_REVIVAL_BANK_BYTES], char *reason, size_t capacity);
/* Reads the bank from the install's executable (cached); 0, or -1 with `reason`. */
int p4_golden_revival_bank_read(uint8_t out[P4_GOLDEN_REVIVAL_BANK_BYTES], char *reason, size_t capacity);
/* The bank in port-owned guest memory (a writable copy: the engine relocates a bank in place), loaded on first use; its guest address, or 0 when it cannot be read (the PS2 bank
 * stays in use, reported once). */
uint32_t p4_golden_revival_bank_guest(void);

#ifdef __cplusplus
}
#endif
#endif
