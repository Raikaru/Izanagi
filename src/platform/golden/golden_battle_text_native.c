/* The executable-resident revival bank in guest memory (include/p4pc/golden_battle_text.h). */
#include "p4pc/golden_battle_text.h"
#include "p4pc/gmem.h"
#include <stdio.h>
#include <string.h>

uint32_t p4_golden_revival_bank_guest(void)
{
    static uint32_t address;
    static int tried;
    uint8_t bank[P4_GOLDEN_REVIVAL_BANK_BYTES];
    char reason[160];
    if (tried) return address;
    tried = 1;
    if (p4_golden_revival_bank_read(bank, reason, sizeof reason)) {
        fprintf(stderr, "Golden battle text: the revival prompt bank is unavailable (%s), the PS2's two-record bank stays in use%c", reason, 10);
        return 0;
    }
    address = p4_gport_alloc((P4_GOLDEN_REVIVAL_BANK_BYTES + 15u) & ~15u, 16);
    if (!address) return 0;
    memcpy(P4_GPTR(uint8_t, address), bank, sizeof bank);
    return address;
}
