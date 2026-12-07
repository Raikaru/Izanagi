/* 00106330: the retail body unchanged in PS2 mode; in Golden mode an id past the 0x1600-flag retail array reads the Golden flag extension instead of the words behind the array. */
#include "p4pc/golden_flags.h"
u32 datGetFlag(s32 bit)
{
    s32 mask;
    s32 idx;

    if (p4_golden_flags_active())
        return p4_golden_flag_get((const u32 *)D_00797560.flags, bit);
    idx = bit / 32;
    mask = bit % 32;

    return (D_00797560.flags[idx] & (1U << mask)) != 0;
}
