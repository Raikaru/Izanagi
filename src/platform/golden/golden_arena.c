#include "golden_arena.h"
#include "p4pc/mod_memory.h"
#include "p4pc/platform.h"
#include <stdio.h>
void p4_golden_arena_declare(size_t bytes)
{
    /* Hard mode scales an enemy unit's HP at datUnitInit; that unit is arena memory (an armed run died at its first encounter with "guest range is outside the mod memory allowlist"). */
    /* The same Golden image has no ELF section evidence: writes inside the EE heap span are then admitted without it (memory_policy.c). */
    p4_mod_memory_allow_heap_writes_without_image(1);
    if (!p4_mod_memory_declare(P4PC_HEAP_OVERFLOW_GUEST, bytes, P4_MOD_MEMORY_READ | P4_MOD_MEMORY_WRITE))
        fprintf(stderr, "p4pc: Golden mode: the overflow arena could not be declared to mods\n");
}
