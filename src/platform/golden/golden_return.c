#include "p4pc/golden_return.h"
#include "p4pc/game_mode.h"
/* The dungeon-return request, as P4G.exe 0x51AD40 (the camp item step), 0x536D00 (the camp skill step) and 0x65B570 (the
 * camp trigger task) do it. The step has accepted the use (the field step is away from the band boundaries, 0x6548A0) and has
 * already taken the item (or the skill's HP/SP) when it raises flag 5121; the camp trigger turns the flag into DUNGEON.BF
 * procedure 5 `dng_escape` (FldCampTriggerRun, the PS2 code the port runs). Golden adds two flags around it: 3164 is set by the
 * field scripts' enter_dungeon for the floors where the escape is forbidden (out_dungeon clears it), 3165 is set by the Sacred
 * Branch (item 0x375) so that dng_escape ignores 3164 and is cleared when the field root task is destroyed (P4G.exe 0x643FDF).
 * While 3164 is set the use is refunded (the item back, the HP and SP back, the item-used cue) and the script answers with its
 * refusal message. */
extern uint32_t datGetFlag(int32_t);
extern void datSetFlag(int32_t, int32_t);
extern int32_t datItemCount(int16_t);
extern void datItemSetCount(int16_t, int32_t);
extern uint32_t datCalcGetHpById(int16_t);
extern uint32_t datCalcGetSpById(int16_t);
extern void datSetUnitHp(int16_t, int16_t);
extern void datSetUnitSp(int16_t, int16_t);
extern void sdkSndStartStream(int32_t, int32_t, int32_t, int32_t);
enum {
    FLAG_RETURN_REQUEST = 5121, FLAG_ESCAPE_FORBIDDEN = 3164, FLAG_ESCAPE_FORCED = 3165,
    ITEM_SACRED_BRANCH = 0x375, STEP_BOUNDARY_EXTRA = 0xA0
};
void p4_golden_item_native_return_commit(int16_t item)
{
    if ((uint16_t)item == ITEM_SACRED_BRANCH) {
        datSetFlag(FLAG_ESCAPE_FORCED, 1);
    } else if (datGetFlag(FLAG_ESCAPE_FORBIDDEN)) {
        datItemSetCount(item, (int32_t)(((uint32_t)datItemCount(item) + 1u) & 0xffu));
        sdkSndStartStream(1, 3, 2, 22);
    }
    datSetFlag(FLAG_RETURN_REQUEST, 1);
}
void p4_golden_skill_native_return_commit(int16_t caster, int32_t hp_cost, int32_t sp_cost)
{
    if (datGetFlag(FLAG_ESCAPE_FORBIDDEN)) {
        if (hp_cost > 0) datSetUnitHp(caster, (int16_t)((datCalcGetHpById(caster) & 0xFFFFu) + (uint32_t)hp_cost));
        if (sp_cost > 0) datSetUnitSp(caster, (int16_t)((datCalcGetSpById(caster) & 0xFFFFu) + (uint32_t)sp_cost));
        sdkSndStartStream(1, 3, 2, 22);
    }
    datSetFlag(FLAG_RETURN_REQUEST, 1);
}
void p4_golden_return_field_left(void) { datSetFlag(FLAG_ESCAPE_FORCED, 0); }
int p4_golden_step_is_return_boundary(int32_t step)
{
    return p4_game_mode() == P4_GAME_MODE_GOLDEN && step == STEP_BOUNDARY_EXTRA;
}
