/* 001065c0: the retail body unchanged in PS2 mode (it clears only 127 of the 128 words); in Golden mode the value extension is cleared with the retail table. */
#include "p4pc/golden_flags.h"
void datClearScriptValues(void)
{
    s32 i = 0;

    if (p4_golden_flags_active())
        p4_golden_flags_clear_value_extension();
    while (i < 0x7F)
    {
        ((DatSaveState *)DAT_007973a0)->scriptValues[i] = 0;
        i = i + 1;
    }
}
