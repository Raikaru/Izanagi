/* 00243950: datCalcEnemyExp. The PS2 body (the enemy table's EXP, bounded by the published enemy banks) plus Golden's difficulty factor: P4G.exe pays an enemy's EXP as
 * (int)((float)exp * factor) (0x465A16..0x465A6E, the defeat reward 0x4659C0), factor 3.0 with flag 4104, 0.4 with flag 4105, else 1.0. PS2 mode never leaves the table value. */
#include "p4pc/game_enemies_native.h"
#include "p4pc/golden_difficulty_hook.h"
u16 datCalcEnemyExp(u8 *unit)
{
    DatUnit *unitRecord = (DatUnit *)unit;
    /* Byte-pointer transport is retained; the field expressions name the established unit and table layouts. */
    if (((DatUnit *)unit)->id >= p4_game_enemies_native_limit()) {
        kAssertFail(D_00635938, 0x1515);
    }
    return (u16)p4_golden_difficulty_native_exp(((DatEnemyUnitInit *)(iGpffffb3c4 + unitRecord->id * 0x3C))->exp);
}
