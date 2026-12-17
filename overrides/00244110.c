/* 00244110: one canonical original equation; only frame/query transport differs. */
#include "p4pc/game_elements_calc_native.h"
#include "datScript_internal.h"
#include "p4pc/game_mode.h"
static void p4_formula_physical_body(const P4GameActionFrame *p4_frame, const P4GameAffinityQuery *p4_query);
/* Golden mode: the physical equation of P4G.exe (FUN_004998e0, operation order kept). The branch is chosen by the SOURCE unit (flag 4 = an enemy, the
 * unit at D_00881460 / DAT_00d8539c): an enemy attacker takes the target's armor into the defense and the level-difference factor; a party attacker
 * gets neither the armor term nor the level factor. It differs from the PS2 body in three places, all read from the exe: (1) the flag-2 skill (Attack)
 * of an enemy is not multiplied by fGpffff82c0 (0.9); (2) a party source gets no level-difference factor; (3) the affinity and the level factor are
 * multiplied in Golden's order ((aff * sqrt) * 10, then the factor). The enemy-source branch of the other skills (the -30 offset, x1.8) is the PS2's. */
static void p4_formula_physical_golden(const P4GameActionFrame *p4_frame, const P4GameAffinityQuery *p4_query)
{
    extern s32 datScriptCmdFlag2Set(void);
    extern f32 sqrtf(f32);
    const int flag2 = datScriptCmdFlag2Set() != 0;
    const int enemySource = datScriptTargetIsNotEnemy() == 0;
    f32 result;
    f32 defense = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
    f32 armor = enemySource ? p4_game_elements_calculation_float(0x20, 0, p4_frame, p4_query) : 0.0f;
    f32 power = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
    f32 attack = p4_game_elements_calculation_float(0xD, 0, p4_frame, p4_query);
    f32 root;
    f32 scaled;
    if (!enemySource) {
        /* a party source: 10 * sqrt(attack / 5 * 30 * power / (5 * 2 * defense)), no armor term and no level factor; Attack halves the power */
        scaled = (attack / 5.0f) * ((flag2 ? power * 0.5f * 30.0f : power * 30.0f) / ((defense + defense) * 5.0f));
        root = sqrtf(scaled) * 10.0f;
        result = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query) * root;
    } else {
        const f32 armorScale = flag2 ? 0.25f * 0.5f : 0.5f * 0.5f;
        scaled = (attack / 5.0f) * ((power * 30.0f) / (((defense + defense) + armor * armorScale) * 0.8f * 5.0f));
        root = sqrtf(scaled);
        {
            const f32 aff = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
            const f32 level = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
            if (flag2) {
                result = level * ((aff * root) * 10.0f);
            } else {
                f32 offset = level * root * 10.0f - 30.0f;
                if (offset <= 0.0f)
                    offset = 1.0f;
                result = aff * (offset * 1.8f);
            }
        }
    }
    datScriptSetResult(result);
}
void datScriptCalcPhysicalDamage(void)
{ p4_formula_physical_body(NULL, NULL); }
static void p4_formula_physical_body(const P4GameActionFrame *p4_frame, const P4GameAffinityQuery *p4_query)
{
    if (p4_game_mode() == P4_GAME_MODE_GOLDEN) {
        p4_formula_physical_golden(p4_frame, p4_query);
        return;
    }
    extern s32 datScriptCmdFlag2Set(void);
    extern f32 sqrtf(f32);
    /* fGpffff82c0: multiplier on the flag-2 branch of the enemy-target physical formula. */
    extern f32 fGpffff82c0;
    /* fGpffff824c: scale on the clamped result, after the 30-point offset. */
    extern f32 fGpffff824c;
    f32 damageTerm;
    f32 scaledTerm;
    f32 powerTerm;
    f32 levelTerm;
    f32 divisor;

    if (datScriptCmdFlag2Set() != 0) {
        if (datScriptTargetIsNotEnemy() != 0) {
            damageTerm = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
            damageTerm += p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
            powerTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query) / 2.0f;
            powerTerm = operandOrderMultiply(30.0f, powerTerm);
            scaledTerm = 5.0f * damageTerm;
            damageTerm = powerTerm / scaledTerm;
            scaledTerm = p4_game_elements_calculation_float(0xD, 0, p4_frame, p4_query) / 5.0f;
            scaledTerm = operandOrderMultiply(damageTerm, scaledTerm);
            powerTerm = sqrtf(scaledTerm);
            damageTerm = 10.0f * powerTerm;
            damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
            damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
        } else {
            damageTerm = p4_game_elements_calculation_float(0x20, 0, p4_frame, p4_query) / 4.0f;
            divisor = 2.0f;
            scaledTerm = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
            levelTerm = damageTerm / divisor;
            powerTerm = levelTerm + divisor * scaledTerm;
            scaledTerm = fGpffff811c * powerTerm;
            damageTerm = scaledTerm;
            powerTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
            powerTerm = operandOrderMultiply(30.0f, powerTerm);
            scaledTerm = operandOrderMultiply(5.0f, damageTerm);
            damageTerm = powerTerm / scaledTerm;
            scaledTerm = p4_game_elements_calculation_float(0xD, 0, p4_frame, p4_query) / 5.0f;
            scaledTerm = operandOrderMultiply(damageTerm, scaledTerm);
            powerTerm = sqrtf(scaledTerm);
            damageTerm = 10.0f * powerTerm;
            damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
            powerTerm = damageTerm * p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
            damageTerm = fGpffff82c0 * powerTerm;
        }
    } else {
        if (datScriptTargetIsNotEnemy() != 0) {
            damageTerm = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
            damageTerm += p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
            powerTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
            powerTerm = operandOrderMultiply(30.0f, powerTerm);
            scaledTerm = 5.0f * damageTerm;
            damageTerm = powerTerm / scaledTerm;
            scaledTerm = p4_game_elements_calculation_float(0xD, 0, p4_frame, p4_query) / 5.0f;
            scaledTerm = operandOrderMultiply(damageTerm, scaledTerm);
            powerTerm = sqrtf(scaledTerm);
            damageTerm = 10.0f * powerTerm;
            damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
            damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
        } else {
            damageTerm = p4_game_elements_calculation_float(0x20, 0, p4_frame, p4_query) / 2.0f;
            divisor = 2.0f;
            scaledTerm = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
            levelTerm = damageTerm / divisor;
            powerTerm = levelTerm + divisor * scaledTerm;
            scaledTerm = fGpffff811c * powerTerm;
            damageTerm = scaledTerm;
            powerTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
            powerTerm = operandOrderMultiply(30.0f, powerTerm);
            scaledTerm = operandOrderMultiply(5.0f, damageTerm);
            damageTerm = powerTerm / scaledTerm;
            scaledTerm = p4_game_elements_calculation_float(0xD, 0, p4_frame, p4_query) / 5.0f;
            scaledTerm = operandOrderMultiply(damageTerm, scaledTerm);
            powerTerm = sqrtf(scaledTerm);
            damageTerm = 10.0f * powerTerm;
            powerTerm = damageTerm * p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
            damageTerm = powerTerm - 30.0f;
            if (damageTerm <= 0.0f)
                damageTerm = 1.0f;
            damageTerm *= fGpffff824c;
            damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
        }
    }
    datScriptSetResult(damageTerm);
}
void p4_game_elements_formula_physical(const P4GameActionFrame *frame, const P4GameAffinityQuery *query)
{ p4_formula_physical_body(frame, query); }
