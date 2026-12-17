/* 001064f0: the retail body unchanged in PS2 mode; in Golden mode an index past the 0x80-word retail table reads the Golden value extension instead of the state behind the table. */
#include "p4pc/golden_flags.h"
u32 datGetScriptValue(s32 index)
{
    if (p4_golden_flags_active())
        return p4_golden_value_get((const u32 *)D_0079B48C, index);
    K_ASSERT(index < 0x80, 0x4AE);
    return D_0079B48C[index];
}
