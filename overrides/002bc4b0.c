/* 002bc4b0: PS2 battle/item detail retains authored descriptions and all
 * retail bank selections. In Golden mode the help banks are Golden's own MSG1
 * banks (HELP/DATMSG.PAK), selected by the item row's kind and bank offset
 * exactly as on the PS2; the window manager admits each record before it
 * draws. A record the bank does not hold is no draw (the PS2 compares with <
 * and so reaches one record past the end; Golden's manager refuses an index it
 * has not got), and the Golden-only item kinds 6..9 have no PS2 bank
 * (datSkillCardHelp, datDressHelp, datItem2Help and datWeapon2Help are not
 * installed): no draw. */
#include "p4pc/game_items_native.h"
#include "p4pc/golden_message_native.h"
#include "p4pc/game_mode.h"
void fclMesWindowDrawItemCategory(f32 inputDepth, s16 item, s32 x, s32 y,
                    s32 inputColor, s32 inputFont, s32 inputMode)
{
    extern s32 itfMesWindowDrawEntry(f32 x, f32 y, f32 scale, s32 color, s32 slotIndex, s32 effect, s32 flags, s32 handle, s32 recordIndex);
    extern s32 itfMesWindowRecordCount(s32 handle);
    u32 category;
    s32 bank;
    s32 record;

    if (p4_game_tables_items_native_registry_description((u32)item)) {
        p4_game_tables_text_draw(p4_game_tables_items_native_description((u32)item),
            (f32)x, (f32)y, inputDepth, (u32)inputColor, (u32)inputFont, (u32)inputMode, 1, 1);
        return;
    }
    category = datEntryGetKind(item);
    switch (category) {
    case 0:
        bank = D_0063F2B0[0];
        break;
    case 1:
        bank = D_0063F2B0[1];
        break;
    case 2:
        bank = D_0063F2B0[2];
        break;
    case 3:
        bank = D_0063F2B0[4];
        break;
    case 4:
        bank = D_0063F2B0[5];
        break;
    case 5:
        bank = D_0063F2B0[7];
        break;
    default:
        return;
    }
    record = (s16)datItemBankOffset(item);
    if (p4_game_mode() == P4_GAME_MODE_GOLDEN &&
        (bank < 0 || record < 0 || (u32)record >= (u32)itfMesWindowRecordCount(bank))) {
        return;
    }
    {
        /* the Golden camp's Show Info card (golden_camp_ui.c) queues the help text on its own draw queue so that it follows the card's panel */
        extern u8 *p4_golden_camp_help_queue(void);
        extern s32 itfMesWindowQueueEntry(f32 x, f32 y, f32 scale, s32 color, s32 slotIndex, s32 effect, s32 flags, s32 handle, s32 recordIndex, u8 *queue);
        u8 *queue = p4_golden_camp_help_queue();
        if (queue) {
            itfMesWindowQueueEntry((f32)x, (f32)y, inputDepth, inputColor, inputFont, inputMode, 1, bank, record, queue);
            return;
        }
    }
    itfMesWindowDrawEntry((f32)x, (f32)y, inputDepth,
                  inputColor, inputFont, inputMode, 1, bank, record);
}
