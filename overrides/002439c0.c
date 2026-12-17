/* 002439c0: datCalcEnemyMoney. The PS2 body (the enemy table's money, bounded by the published enemy banks) plus Golden's difficulty factor: P4G.exe 0x496EC0 pays an enemy's
 * money as (int)((float)money * factor) (factor 5.0 with flag 4106, 0.4 with flag 4107, else 1.0) for the defeat reward and for the kind-6 money roll that also calls it. */
#include "p4pc/game_enemies_native.h"
#include "p4pc/golden_difficulty_hook.h"
u16 datCalcEnemyMoney(u8 *unit)
{
    DatUnit *unitRecord = (DatUnit *)unit;
    /* Byte-pointer transport is retained; the field expressions name the established unit and table layouts. */
    if (((DatUnit *)unit)->id >= p4_game_enemies_native_limit()) {
        kAssertFail(D_00635938, 0x152A);
    }
    return (u16)p4_golden_difficulty_native_money(((DatEnemyUnitInit *)(iGpffffb3c4 + unitRecord->id * 0x3C))->money);
}
