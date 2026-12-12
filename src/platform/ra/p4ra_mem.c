/* The one view of the PS2's memory the achievement systems read: see p4ra_mem.h. */
#include "p4ra_mem.h"

#include <string.h>

#include "p4pc/guest.h"

uint32_t p4ra_mem_read(uint32_t address, uint8_t *buffer, uint32_t bytes)
{
    if (bytes == 0 || address < P4RA_RAM_FIRST || (uint64_t)address + bytes - 1u > P4RA_RAM_LAST) {
        return 0;
    }
    memcpy(buffer, P4_G2H(address), bytes);
    return bytes;
}
