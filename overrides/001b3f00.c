/* 001b3f00: btlMainRevivalMesInit, the revival prompt. The PS2 body opens its two-record bank (D_005F7000) at record 1 (the item). Golden (P4G.exe 0x478D90..0x478DD0) opens its own
 * three-record bank and picks record 1 (the item) or, while the difficulty's battle retry flag 4109 is set, record 2 (the retry prompt: 0x478DB8, `flag ? 2 : 1`). In Golden mode
 * the bank is the executable's (golden_battle_text.h); if it cannot be read the PS2 bank and record 1 stay. */
#include "p4pc/golden_difficulty_hook.h"
#include "p4pc/guest.h"
void btlMainRevivalMesInit(void) {
    s64 *p = *(s64 * *)&((BtlBattleState *)D_0076449C)->selectedAction;
    u8 *t;
    u8 *bank = (u8 *)(&D_005F7000);
    s32 record = 1;
    if (p4_golden_difficulty_active()) {
        const u32 golden = p4_golden_revival_bank_guest();
        if (golden) {
            bank = (u8 *)P4_G2H(golden);
            if (p4_golden_difficulty_native_battle_retry()) record = 2;
        }
    }

    nmMesWindowOpenCurrent(bank);
    nmMesWindowShowCurrentRecord(record);
    nmMesWindowSetCurrentFlag(0);
    nmMesWindowSetCurrentParam(0);
    t = (u8 *)btlFormationCreateSlotPacket(3, 0xFFF);
    *(s64 *)&((BtlPacket *)t)->actionUID = *p;
    btlPacketEnqueue(t, 0);
    btlPacketEnqueue((u8 *)btlCameraCreateSetStatePacket((BtlAction *)(NULL), (u16)(0x2B)), 0);
}
