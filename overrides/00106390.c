/* 00106390: the retail body unchanged in PS2 mode; in Golden mode an id past the 0x1600-flag retail array sets or clears the Golden flag extension instead of the words behind the array. */
#include "p4pc/golden_flags.h"
void datSetFlag(s32 flagId, s32 enabled)
{
    s32 idx;
    s32 bit;

    if (p4_golden_flags_active() && ((flagId < 0) || (flagId >= 0x1600)))
    {
        p4_golden_flag_set((u32 *)D_0079B1CC, flagId, enabled);
        return;
    }
    if ((flagId < 0) || (flagId >= 0x1600))
    {
        FUN_0046d730(__FILE__, 0x471);
    }
    if (flagId == 0x1576)
    {
        func_00440b68(&iGpffff9b18);
    }
    idx = flagId / 32;
    bit = 1 << (flagId % 32);
    if (enabled != 0)
    {
        D_0079B1CC[idx] |= bit;
    }
    else
    {
        D_0079B1CC[idx] &= ~bit;
    }
}
