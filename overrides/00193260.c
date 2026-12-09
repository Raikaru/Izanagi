/* 00193260: btlIsLeaderStandardUnit, the "may the party be revived" test of the battle's defeat state (btlMainActionUpdate: 9 = the revival prompt, else LOSE). The PS2 body asks
 * whether the leader holds the revival item 0x31E. Golden (P4G.exe 0x478C5C..0x478C9E, the action state's update) answers yes as well when the difficulty's battle retry flag
 * 4109 is set: the party is revived and the fight goes on without the item (the REVIVAL state then skips the item's consumption, btlMainRevivalUpdate 001b4630). */
#include "btl_effect_internal.h"
#include "btl_action_internal.h"
#include "p4pc/golden_difficulty_hook.h"
s32 btlIsLeaderStandardUnit(u8 *unusedAction)
{
    u8 *base;
    s32 flags;

    base = iGpffffb3ac;
    flags = ((BtlBattleState *)base)->battleFlags;
    if ((flags & 0x20000000) != 0) {
        return 0;
    }
    if ((flags & 0x10000000) != 0) {
        return 0;
    }
    if ((((BtlBattleState *)base)->flags & 0x800000) != 0) {
        if (p4_golden_difficulty_native_battle_retry()) {
            return 1;
        }
        return datCalcIsStandardUnit(
            (s32)((BtlAction *)((BtlBattleState *)base)->selectedAction)->unit->datUnit,
            0x31E);
    }
    return 0;
}
