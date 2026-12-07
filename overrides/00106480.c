/* 00106480: the retail body unchanged in PS2 mode; in Golden mode the flag extension is cleared with the retail flag words. */
#include "p4pc/golden_flags.h"
void datClearFlags(void)
{
    s32 i = 0;

    if (p4_golden_flags_active())
        p4_golden_flags_clear_flag_extension();
    while (i < 0xB0)
    {
        ((DatSaveState *)DAT_007973a0)->flags[i] = 0;
        i = i + 1;
    }
}
