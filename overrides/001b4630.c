/* 001b4630: btlMainRevivalUpdate. The PS2 body, except that Golden does not consume the revival item 0x31E while the difficulty's battle retry flag 4109 is set
 * (P4G.exe 0x4797D5: `if (!(flags[0x200] & 0x2000)) item 0x31E count - 1`): the party was revived by the setting, not by the item. */
#include "btl_effect_internal.h"
#include "btl_action_internal.h"
#include "p4pc/golden_difficulty_hook.h"
s32 btlMainRevivalUpdate(void)
{
    s64 *actionUID;
    u8 *endedBattle;
    u8 *resumedBattle;
    u8 *resultBattle;

    actionUID = (s64 *)(((BtlBattleState *)D_0076449C)->selectedAction);
    if (btlUnitRecordFindByActionUID(*actionUID, (s64)0x3FFFFFFFFFFFFFFF) == 0) {
        if (!p4_golden_difficulty_native_battle_retry()) {
            datItemSetCount(0x31E, ((datItemCount(0x31E) & 0xFF) - 1) & 0xFF);
        }
        btlActionEnableQueue();
        if (btlCheckBattleEnd() == 0) {
            resumedBattle = D_0076449C;
            *(s32 *)&((BtlBattleState *)resumedBattle)->flags &= ~0x80;
            if (btlTargetCanControlDamagePhase() == 1) {
                btlDamageSetSource(*(u8 * *)&((BtlBattleState *)D_0076449C)->uiTask, 1);
            }
            btlPacketEnqueue((u8 *)btlCameraCreateSetStatePacket((BtlAction *)(actionUID), (u16)(0x24)), 0);
        } else {
            endedBattle = D_0076449C;
            *(s32 *)&((BtlBattleState *)endedBattle)->flags |= 0x80;
            resultBattle = D_0076449C;
            *(s32 *)&((BtlBattleState *)resultBattle)->flags |= 0x80000;
        }
        return 8;
    }
    return 0;
}
