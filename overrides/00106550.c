/* 00106550: the retail body unchanged in PS2 mode; in Golden mode an index past the 0x80-word retail table writes the Golden value extension instead of the state behind the table. */
#include "p4pc/golden_flags.h"
void datSetScriptValue(s32 index, u32 value)
{
    if (p4_golden_flags_active())
    {
        p4_golden_value_set((u32 *)D_0079B48C, index, value);
        return;
    }
    K_ASSERT(index < 0x80, 0x4B9);
    D_0079B48C[index] = value;
}
