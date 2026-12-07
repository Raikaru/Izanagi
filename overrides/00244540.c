/* 00244540: one canonical original equation; only frame/query transport differs. */
#include "p4pc/game_elements_calc_native.h"
#include "datScript_internal.h"
#include "p4pc/game_mode.h"
static void p4_formula_magic_body(const P4GameActionFrame *p4_frame, const P4GameAffinityQuery *p4_query);
/* Golden mode: the magic equation of P4G.exe (FUN_00499f70, operation order kept). A party source (flag 4 clear) gets neither the level-difference factor
 * nor the magic tier bonus nor the target's armor; an enemy source is the PS2 equation in Golden's multiplication order. */
static void p4_formula_magic_golden(const P4GameActionFrame *p4_frame, const P4GameAffinityQuery *p4_query)
{
    extern f32 sqrtf(f32);
    const int enemySource = datScriptTargetIsNotEnemy() == 0;
    f32 result;
    f32 defense = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
    f32 armor = enemySource ? p4_game_elements_calculation_float(0x20, 0, p4_frame, p4_query) : 0.0f;
    f32 power = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
    f32 attack = p4_game_elements_calculation_float(0xD, 1, p4_frame, p4_query);
    f32 scaled;
    f32 root;
    if (!enemySource) {
        scaled = (attack / 5.0f) * ((power * 30.0f) / ((defense + defense) * 5.0f));
        root = sqrtf(scaled) * 10.0f;
        result = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query) * root;
    } else {
        f32 level, tier, total;
        scaled = (attack / 5.0f) * ((power * 30.0f) / (((defense + defense) + armor * 0.5f * 0.5f) * 0.8f * 5.0f));
        root = sqrtf(scaled);
        level = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
        tier = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_MAGIC_TIER_BONUS, 0, p4_frame, p4_query);
        total = (level * root * 10.0f + tier) - 30.0f;
        if (total <= 0.0f)
            total = 1.0f;
        total = total + total;
        result = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query) * total;
    }
    datScriptSetResult(result);
}
void datScriptCalcMagicDamage(void)
{ p4_formula_magic_body(NULL, NULL); }
static void p4_formula_magic_body(const P4GameActionFrame *p4_frame, const P4GameAffinityQuery *p4_query)
{
    if (p4_game_mode() == P4_GAME_MODE_GOLDEN) {
        p4_formula_magic_golden(p4_frame, p4_query);
        return;
    }
    extern f32 sqrtf(f32);
    /* fGpffff824c: scale on the clamped result, after the 30-point offset. */
    extern f32 fGpffff824c;
    f32 damageTerm;
    f32 baseDamage;
    f32 scaledTerm;
    f32 powerTerm;
    f32 combinedTerm;
    f32 divisor;

    if (datScriptTargetIsNotEnemy() != 0) {
        damageTerm = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
        damageTerm += p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
        powerTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
        powerTerm = operandOrderMultiply(30.0f, powerTerm);
        scaledTerm = 5.0f * damageTerm;
        damageTerm = powerTerm / scaledTerm;
        scaledTerm = p4_game_elements_calculation_float(0xD, 1, p4_frame, p4_query) / 5.0f;
        scaledTerm = operandOrderMultiply(damageTerm, scaledTerm);
        powerTerm = sqrtf(scaledTerm);
        baseDamage = 10.0f * powerTerm;
        baseDamage *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
        damageTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
        scaledTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_MAGIC_TIER_BONUS, 0, p4_frame, p4_query);
        damageTerm = scaledTerm + baseDamage * damageTerm;
    } else {
        damageTerm = p4_game_elements_calculation_float(0x20, 0, p4_frame, p4_query) / 2.0f;
        divisor = 2.0f;
        scaledTerm = p4_game_elements_calculation_float(0xE, 2, p4_frame, p4_query);
        combinedTerm = damageTerm / divisor;
        powerTerm = combinedTerm + divisor * scaledTerm;
        scaledTerm = fGpffff811c * powerTerm;
        damageTerm = scaledTerm;
        powerTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_SKILL_POWER, 0, p4_frame, p4_query);
        powerTerm = operandOrderMultiply(30.0f, powerTerm);
        scaledTerm = operandOrderMultiply(5.0f, damageTerm);
        damageTerm = powerTerm / scaledTerm;
        scaledTerm = p4_game_elements_calculation_float(0xD, 1, p4_frame, p4_query) / 5.0f;
        scaledTerm = operandOrderMultiply(damageTerm, scaledTerm);
        powerTerm = sqrtf(scaledTerm);
        baseDamage = 10.0f * powerTerm;
        damageTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_LEVEL_FACTOR, 0, p4_frame, p4_query);
        scaledTerm = p4_game_elements_calculation_float(DAT_SCRIPT_TERM_MAGIC_TIER_BONUS, 0, p4_frame, p4_query);
        combinedTerm = scaledTerm + baseDamage * damageTerm;
        scaledTerm = 30.0f;
        damageTerm = combinedTerm - scaledTerm;
        if (damageTerm <= 0.0f)
            damageTerm = 1.0f;
        damageTerm *= 2.0f;
        damageTerm *= p4_game_elements_calculation_float(DAT_SCRIPT_TERM_TARGET_AFFINITY_PCT, 0, p4_frame, p4_query);
    }
    datScriptSetResult(damageTerm);
}
void p4_game_elements_formula_magic(const P4GameActionFrame *frame, const P4GameAffinityQuery *query)
{ p4_formula_magic_body(frame, query); }
