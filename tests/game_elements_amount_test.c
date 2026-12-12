/* ACTUAL production amount/term/formula overrides, not reimplemented math.
 * Engine queries, source transport and RNG are explicit synthetic probes.
 * This is an equation/state/order witness, NOT native battle/UI admission. */
#include <assert.h>
#include <math.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#define TYPE_H
 typedef uint8_t u8; typedef int8_t s8; typedef uint16_t u16; typedef int16_t s16;
 typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef int64_t s64; typedef float f32;
#include "p4pc/game_elements_calc_native.h"
#include "p4pc/game_skills_native.h"
#include "p4pc/game_tables.h"
#include "p4pc/game_mode.h"
#include "p4pc/game_damage_stage.h"
#include "p4pc/game_recovery_stage.h"
#include "datScript_internal.h"
#include "dat_skill_entry_internal.h"
#include "dat_enemy_internal.h"
#include "operand_order_internal.h"
/* Exact scalar views consumed by these equations, pinned in datUnit_internal.h,
 * datCalc.c and btl_effect_internal.h; no host-pointer-bearing guest layout. */
typedef struct DatUnit {
    u16 flags, id, id2; u8 level, pad07; u16 hp, sp; u32 bad; s8 tactic;
    u8 unknown11[0x1b]; u16 message; u8 pad2e[2];
} DatUnit;
typedef struct DatCalcUnitState {
    u8 pad00[0x14]; u32 buffFlags, consumedFlags; u8 rest[0x14];
} DatCalcUnitState;
typedef struct BtlBattleState {
    u8 pad00[0xc58]; u16 partyActionCount, padc5a, padc5c, escapeCount;
} BtlBattleState;
_Static_assert(sizeof(DatUnit) == 0x30 && offsetof(DatUnit, hp) == 8 && offsetof(DatUnit, bad) == 12, "actual unit fields");
_Static_assert(offsetof(DatCalcUnitState, consumedFlags) == 0x18 && sizeof(DatCalcUnitState) == 0x30, "actual consumed flags");
_Static_assert(sizeof(DatSkillEntry) == 40 && sizeof(DatEnemyUnitInit) == 60, "actual source row strides");
#define MEMBER_OFFSET(T, M) ((s32)offsetof(T, M))
#define PERSONA_STAT_MAG 1
static u8 *byteAddressAdd(u32 offset, u8 *base) { return base + offset; }
static u16 *D_00881460[1], *D_00881464[1], D_0088146C[1], D_00881474[1];
static s32 D_00881468[1], D_00881470[1];
static u8 *iGpffffb3b8, *iGpffffb3c4, *DAT_007644A8, *DAT_0076449c;
static f32 level_factors[190], level_steps[32];
static s16 tier_factors[10], extra_factors[21];
static u8 *DAT_007644E4 = (u8 *)level_factors, *DAT_007644E8 = (u8 *)level_steps;
static u8 *DAT_007644F0 = (u8 *)tier_factors, *DAT_007644F4 = (u8 *)extra_factors;
static f32 D_00761260 = 1.25f, fGpffff811c = 0.75f, fGpffff824c = 2.0f, fGpffff82c0 = 0.5f;
f32 iGpffff8170 = 0.7f, fGpffff82c4 = 1.2f, fGpffff82c8 = 1.4f, fGpffff80bc = 1.6f;
f32 fGpffff82cc = 0.8f, fGpffff809c = 0.6f;
static u8 D_00635938[1], D_00635980[1];
static unsigned enabled, rng_calls, primary_calls, rider_calls, skill_uses, actual_affinities, provided_affinities;
static u32 rng_state, legacy_leaf, actual_leaf, actual_family, actual_flags, source_word, target_word;
static unsigned traits, source_reads, target_reads;
static uint32_t max_heal_skill;
static u16 synthetic_max_hp;
static int synthetic_max_hp_enabled;
int p4_game_skill_max_heal(uint32_t skill) { return max_heal_skill && skill == max_heal_skill; }
static u32 offense_flags, offense_leaf, requested_skill;
static unsigned offense_calls;
static f32 source_accessory_fraction = 0.1f;
static DatUnit *source_unit, *target_unit;
uint32_t p4_game_elements_native_offensive_effects(void *unit, uint32_t leaf)
{
    assert(unit == source_unit);
    ++offense_calls;
    return leaf == offense_leaf ? offense_flags : 0;
}
/* The native Ignore Resist test (game_elements_native.c, exercised by game_elements_affinity_test) over this harness's rows:
 * a weapon attack is a skill whose row has the weapon flag, as datCalcUsesWeaponProperties reads it. */
uint32_t p4_game_elements_native_ignore_resist(void *source, uint32_t skill, const P4GameActionFrame *frame, uint32_t word)
{
    if (!(word & P4_AFF_RESIST) || !frame || !p4_game_action_element_is_physical(&frame->element) ||
        !(DAT_007644A8[skill * 40] & 2) ||
        !(p4_game_elements_native_offensive_effects(source, frame->element.element_id) & P4_OFFENSE_IGNORE_RESIST))
        return word;
    return p4_game_affinity_ignore_resist(word);
}
static unsigned golden_enabled, golden_lookups;
static u32 golden_flags, golden_selected;
static DatUnit *golden_units;
int p4_golden_battle_rows_enabled(void) { return (int)golden_enabled; }
static P4GameMode test_game_mode = P4_GAME_MODE_PS2;
P4GameMode p4_game_mode(void) { return test_game_mode; }
uint32_t p4_golden_skill_flags(uint32_t id) { assert(id == 10); return golden_flags; }
uint32_t p4_golden_skill_selector(uint32_t id) { return (p4_golden_skill_flags(id) >> 9) & 15u; }
uint32_t p4_golden_skill_unit_guest(uint32_t selector)
{
    assert(selector > 0 && selector <= 15);
    ++golden_lookups; golden_selected = selector;
    return (uint32_t)(uintptr_t)&golden_units[selector - 1];
}
static jmp_buf failure;
static int expecting_failure;
static u32 failed_line;
static void kAssertFail(const void *file, s32 line)
{
    (void)file; assert(expecting_failure); failed_line = (u32)line; longjmp(failure, 1);
}
#define K_ASSERT(C, L) do { if (!(C)) kAssertFail(D_00635980, L); } while (0)
_Noreturn void p4_game_elements_native_calculation_refuse(int32_t result)
{ (void)result; kAssertFail(D_00635980, 0xf000); abort(); }
int p4_game_elements_native_enabled(void) { return (int)enabled; }
int p4_game_skill_registered(uint32_t id) { return id < 576 || id == 1024; }
int p4_game_skill_active(uint32_t id) { return id < 440 || id == 1024; }
/* Unexpanded enemy banks: the retail 0x150 domain. */
uint32_t p4_game_enemies_native_limit(void) { return 0x150u; }
void p4_game_elements_native_skill_use(uint32_t id) { assert(p4_game_skill_active(id)); ++skill_uses; }
static P4GameActionFrame action_frame(u32 skill, u32 component, u32 options)
{
    return (P4GameActionFrame){.element = {1, actual_leaf, component == P4_ACTION_COMPONENT_INSTANT_KO ? 1u :
        component == P4_ACTION_COMPONENT_STATUS ? 2u : 0u, actual_flags, actual_family, component},
        .skill_id = skill, .source_kind = P4_ACTION_ELEMENT_SKILL, .source_id = skill, .native_options = options};
}
void p4_game_elements_native_primary_frame(void *unit, uint32_t skill, uint32_t options, P4GameActionFrame *out)
{
    assert(unit == source_unit); ++primary_calls; p4_game_elements_native_skill_use(skill);
    *out = action_frame(skill, P4_ACTION_COMPONENT_DAMAGE, options);
}
void p4_game_elements_native_action_frame(void *unit, uint32_t skill, uint32_t component, uint32_t payload,
    uint32_t options, P4GameActionFrame *out)
{
    assert(unit == source_unit && payload); ++rider_calls; p4_game_elements_native_skill_use(skill);
    *out = action_frame(skill, component, options);
}
uint32_t p4_game_elements_native_affinity(void *unit, const P4GameActionFrame *frame)
{
    assert(frame && frame->element.element_id == actual_leaf); ++actual_affinities;
    if (unit == source_unit) { ++source_reads; return source_word; }
    assert(unit == target_unit); ++target_reads; return target_word;
}
uint32_t p4_game_elements_native_affinity_query(void *unit, const P4GameActionFrame *frame, const P4GameAffinityQuery *query)
{
    assert(unit == target_unit);
    if (query && query->mode == P4_AFFINITY_QUERY_PROVIDED) { ++provided_affinities; return query->value; }
    return p4_game_elements_native_affinity(unit, frame);
}
static u32 RpRandom(void) { ++rng_calls; rng_state = rng_state * 1664525u + 1013904223u; return rng_state; }
static DatUnit *as_unit(const void *unit) { assert(unit == source_unit || unit == target_unit); return (DatUnit *)unit; }
static s32 datCalcGetLevel(const void *unit) { return as_unit(unit)->level; }
static s32 datCalcGetHp(const void *unit) { return as_unit(unit)->hp; }
static u16 datCalcMaxHp(const void *unit) {
    as_unit(unit);
    return synthetic_max_hp_enabled ? synthetic_max_hp : (u16)(500 + as_unit(unit)->level);
}
static u16 datCalcMaxSp(const void *unit) { return (u16)(200 + as_unit(unit)->level); }
static s32 datCalcGetBattleStat(const void *unit, u32 index) { return (s32)(30 + as_unit(unit)->level + index * 3); }
static s32 datCalcGetWeaponProperty(const void *unit, s32 kind) { return (s32)(40 + as_unit(unit)->level + kind * 5); }
static s32 datCalcGetArmorProperty(const void *unit, s32 kind) { return (s32)(20 + as_unit(unit)->level + kind * 4); }
static s32 datCalcEnemyHasTableFlag(const void *unit) { return (as_unit(unit)->flags & 4u) && (traits & 1u); }
static s32 datCalcSkillElement(void *unit, u16 skill) { (void)unit; assert(p4_game_skill_registered(skill)); return (s32)legacy_leaf; }
static s32 datCalcStatusElement(s16 skill, s32 mask) { (void)skill; return mask == 0x80000 ? (legacy_leaf == 6 ? 6 : 7) : 9; }
static s32 datCalcGetAffinity(u8 *unit, s32 leaf)
{
    assert(leaf >= 0 && leaf < 19);
    if ((void *)unit == source_unit) { ++source_reads; return (s32)source_word; }
    assert((void *)unit == target_unit); ++target_reads; return (s32)target_word;
}
static s32 datCalcElementBit(s16 leaf) { assert(leaf >= -1 && leaf < 19); return leaf == 0 ? 2 : 0; }
static f32 datCalcBuffMultiplier(u8 *unit, s32 kind, u16 skill) { (void)skill; as_unit(unit); return traits & 2u ? 1.0f + kind * 0.1f : 1.0f; }
static s32 datCalcAccessoryProperty(DatUnit *unit) { return traits & 4u ? (unit == source_unit ? 0xbd : 0xc1) : 0; }
static f32 datCalcAccessoryFraction(DatUnit *unit) { as_unit(unit); return unit == source_unit ? source_accessory_fraction : 0.1f; }
static s32 datCalcHasRequestedSkill(DatUnit *unit, s32 skill) { as_unit(unit); return ((traits & 8u) && !(skill & 1)) || (u32)skill == requested_skill; }
static s32 datCalcCountEquipmentProperty(u8 *unit, s32 property) { as_unit(unit); return (traits & 16u) && !(property & 1); }
static s32 datCalcHasEquipmentProperty(u8 *unit, s32 property) { as_unit(unit); return (traits & 32u) && (property & 1); }
static s32 datGetFlag(s32 flag) { return (traits & 64u) && (flag & 1); }
static s32 datCalcIsGuarding(u16 *unit) { return unit == (u16 *)target_unit && (traits & 128u); }
void datScriptSetResult(s32 value) { D_00881474[0] |= 1; D_00881468[0] = value; }
static s32 datScriptTargetIsNotEnemy(void) { K_ASSERT(D_00881460[0], 0x1fd); return !(*D_00881460[0] & 4u); }
static s32 datScriptCmdFlag2Set(void) { assert(p4_game_skill_active(D_0088146C[0])); return DAT_007644A8[D_0088146C[0] * 40] & 2u; }
#include "../overrides/00245030.c"
#include "../overrides/00244110.c"
#include "../overrides/00244540.c"
#include "../overrides/002447c0.c"
#include "../overrides/00244870.c"
#include "../overrides/002449c0.c"
#include "../overrides/00244ad0.c"
#include "../overrides/00244b10.c"
#include "../overrides/00244c10.c"
#include "../overrides/00244cf0.c"
#include "../overrides/00244e20.c"
static void datCalcFormulaNoop(void) { }
void (*D_00635950[11])(void) = {datCalcFormulaNoop, datScriptCalcPhysicalDamage, datScriptCalcMagicDamage,
    datCalcFormulaTerms13And1A, datScriptCalcHitRate, datCalcFormulaScaledRatio, datCalcFormulaPassCalc15,
    datCalcFormulaWeightedRatio, datCalcFormulaInverseRatio, datScriptCalcPhysicalDamageScaled, datCalcFormulaRatioOfProducts};
#include "../overrides/00244f60.c"
/* The stages ask for a party source's active persona record only while a
 * modifier is registered. */
static unsigned persona_reads;
static u16 datPersonaGetRecordId(u16 party) { assert(party == source_unit->id); ++persona_reads; return 0x2a; }
static u8 datPersonaGetLevelByPcId(u16 party) { assert(party == source_unit->id); ++persona_reads; return 31; }
uint32_t p4_side_ailment_native_leaf(void *unit) { (void)unit; return 0; }
/* Golden's difficulty: the override asks for the factor of a hit; the pure tables have their own test (golden_difficulty_test.c). */
static float test_taken = 1.0f, test_given = 1.0f;
int p4_golden_difficulty_active(void) { return test_game_mode == P4_GAME_MODE_GOLDEN; }
void p4_golden_difficulty_trace_hit(int enemy_source, int32_t base, float attack, float defense, float status, float passive, int32_t work, int32_t damage)
{ (void)enemy_source; (void)base; (void)attack; (void)defense; (void)status; (void)passive; (void)work; (void)damage; }
float p4_golden_difficulty_native_damage(int enemy_source)
{ return test_game_mode == P4_GAME_MODE_GOLDEN ? (enemy_source ? test_taken : test_given) : 1.0f; }
#include "../overrides/00235520.c"

typedef struct Receipt {
    s32 amount, result, parameter; u16 command, flags;
    u32 rng, calls, source_reads, target_reads;
    DatUnit source, target;
} Receipt;
static DatUnit initial_source, initial_target;
static void reset(u32 skill, u32 is_enabled)
{
    *source_unit = initial_source; *target_unit = initial_target;
    enabled = is_enabled; rng_state = 0x12345678u; rng_calls = primary_calls = rider_calls = skill_uses = 0;
    actual_affinities = provided_affinities = source_reads = target_reads = 0;
    D_0088146C[0] = 33; D_00881474[0] = 0xfaceu; D_00881468[0] = 1234; D_00881470[0] = -99;
    D_00881460[0] = (u16 *)target_unit; D_00881464[0] = (u16 *)source_unit;
    assert(p4_game_skill_active(skill));
}
static Receipt receipt(s32 amount)
{
    return (Receipt){amount, D_00881468[0], D_00881470[0], D_0088146C[0], D_00881474[0],
        rng_state, rng_calls, source_reads, target_reads, *source_unit, *target_unit};
}
static void same(const Receipt *left, const Receipt *right)
{
    assert(left->amount == right->amount && left->result == right->result && left->parameter == right->parameter);
    assert(left->command == right->command && left->flags == right->flags && left->rng == right->rng && left->calls == right->calls);
    assert(left->source_reads == right->source_reads && left->target_reads == right->target_reads);
    assert(!memcmp(&left->source, &right->source, sizeof left->source) && !memcmp(&left->target, &right->target, sizeof left->target));
}
static void amount_case(u32 skill, u32 channel, u32 outcome, u32 options)
{
    reset(skill, 0);
    const Receipt original = receipt(datCalcSkillAmount((u16)skill, (u8 *)source_unit, (u8 *)target_unit, 3, (u16)outcome, 2, options, (u8)channel));
    assert(!primary_calls && !rider_calls && !skill_uses && !actual_affinities);
    reset(skill, 1);
    P4GameActionFrame frame = action_frame(skill, P4_ACTION_COMPONENT_DAMAGE, options);
    const Receipt full = receipt(p4_game_elements_native_amount(skill, source_unit, target_unit, 3, outcome, 2, options, channel, &frame, NULL));
    same(&original, &full);
    assert(!primary_calls && !rider_calls); /* Caller frame is never recomputed. */
    reset(skill, 1);
    const Receipt direct = receipt(datCalcSkillAmount((u16)skill, (u8 *)source_unit, (u8 *)target_unit, 3, (u16)outcome, 2, options, (u8)channel));
    same(&original, &direct);
    assert(primary_calls <= 1 && !rider_calls);
}
/* With the same formula inputs and RNG, kind 14 divides the unmodified
 * damage by the rolled hit count; ordinary kind 1 must not divide it. */
static void split_damage(DatSkillEntry *row)
{
    const DatSkillEntry saved = *row;
    row->damageClass = 1;
    row->effectKind = 1;
    reset(10, 0);
    const s32 whole = datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 1, 1);
    assert(whole < -1);
    static const u16 counts[] = {1, 2, 3, 8};
    for (unsigned i = 0; i < sizeof counts / sizeof counts[0]; ++i) {
        reset(10, 0);
        assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, counts[i], 1, 1, 1, 1) == whole);
        row->effectKind = 14;
        reset(10, 0);
        s32 expected = -whole / counts[i];
        if (expected < 1) expected = 1;
        assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, counts[i], 1, 1, 1, 1) == -expected);
        row->effectKind = 1;
    }
    *row = saved;
}
/* Final-damage stage over the real equation (game_damage_stage.c linked as
 * built): no registered modifier is retail; a consulted modifier that leaves
 * the hit alone changes nothing; challenge + hard-mode modifiers compose. */
static unsigned stage_consulted;
static P4GameDamageHit stage_seen;
static int stage_decline(void *user, const P4GameDamageHit *hit, double *value)
{
    (void)user; (void)value; ++stage_consulted; stage_seen = *hit; return 0;
}
/* SEVERE DAMAGE: opposite sides by the unit the hit was aimed at. */
static int stage_severe(void *user, const P4GameDamageHit *hit, double *value)
{
    (void)user;
    if (hit->source_side == hit->origin_side) return 0;
    double factor = hit->source_side == P4_DAMAGE_SIDE_ENEMY ? 1.5 : 0.75;
    if (hit->hit_kind == P4_DAMAGE_HIT_CRITICAL || hit->hit_kind == P4_DAMAGE_HIT_WEAK) factor *= 1.25;
    *value = factor;
    return 1;
}
static int stage_hard_scale(void *user, const P4GameDamageHit *hit, double *value)
{
    (void)user;
    if (hit->target_side != P4_DAMAGE_SIDE_PARTY) return 0;
    *value = 1.2;
    return 1;
}
static int stage_hard_floor(void *user, const P4GameDamageHit *hit, double *value)
{
    (void)user; (void)hit; *value = 3.0; return 1;
}
static Receipt stage_run(u8 *target, u32 channel, u32 outcome, u32 hit_kind, u32 options)
{
    reset(10, 0);
    return receipt(datCalcSkillAmount(10, (u8 *)source_unit, target, 3, (u16)outcome, (u16)hit_kind, (s32)options, (u8)channel));
}
static void stage_parity(DatSkillEntry *row)
{
    static const u8 effects[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    static const u32 outcomes[] = {1, 0x400, 2}, kinds[] = {1, 2, 4, 16};
    const P4GameDamageModifierDesc decline = {"test.decline", 0, 0, P4_DAMAGE_MULTIPLY, stage_decline, NULL};
    unsigned eligible_total = 0;
    assert(!p4_game_damage_native_active());
    for (unsigned i = 0; i < sizeof effects; ++i) {
        row->effectKind = row->spEffectKind = effects[i];
        row->damageClass = (i & 1) ? 1 : 2;
        for (u32 channel = 1; channel <= 2; ++channel)
            for (unsigned o = 0; o < 3; ++o)
                for (unsigned k = 0; k < 4; ++k)
                    for (u32 options = 0; options < 2; ++options) {
                        const Receipt plain = stage_run((u8 *)target_unit, channel, outcomes[o], kinds[k], options);
                        uint32_t handle = 0;
                        assert(p4_game_damage_register(&decline, &handle) == P4_DAMAGE_OK);
                        stage_consulted = 0;
                        const Receipt observed = stage_run((u8 *)target_unit, channel, outcomes[o], kinds[k], options);
                        assert(p4_game_damage_unregister(handle) == P4_DAMAGE_OK);
                        same(&plain, &observed);
                        const unsigned eligible = channel == 1 && outcomes[o] == 1 && !options && kinds[k] != 16 &&
                            (effects[i] == 1 || effects[i] == 6 || effects[i] == 12 || effects[i] == 14 || effects[i] == 16);
                        assert(stage_consulted == eligible);
                        if (eligible)
                            assert(stage_seen.stock == -plain.amount && stage_seen.hit_kind == kinds[k] &&
                                stage_seen.skill_id == 10 && !stage_seen.resolved && !stage_seen.reflected &&
                                stage_seen.element_valid && stage_seen.element_id == legacy_leaf &&
                                stage_seen.source_status == initial_source.bad && stage_seen.target_status == initial_target.bad &&
                                stage_seen.origin == P4_DAMAGE_ORIGIN_UNKNOWN &&
                                stage_seen.source_persona == ((initial_source.flags & 4) ? 0u : 0x2au) &&
                                stage_seen.source_persona_level == ((initial_source.flags & 4) ? 0u : 31u));
                        eligible_total += eligible;
                    }
    }
    assert(eligible_total == 15 && !p4_game_damage_native_active());
}
/* Recovery stage over the real equation: only the formula heal (effect 2) on
 * the HP channel that the outcome delivers, never an item or another effect;
 * a consulted modifier that declines changes nothing, and a factor composes
 * after Divine Grace and the variance, converted once. */
static unsigned recovery_consulted;
static P4GameRecoveryHit recovery_seen;
static double recovery_factor;
static int recovery_decline(void *user, const P4GameRecoveryHit *hit, double *value)
{
    (void)user; (void)value; ++recovery_consulted; recovery_seen = *hit; return 0;
}
static int recovery_scale(void *user, const P4GameRecoveryHit *hit, double *value)
{
    (void)user; recovery_seen = *hit; *value = recovery_factor; return 1;
}
static void recovery_parity(DatSkillEntry *row)
{
    static const u8 effects[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    static const u32 outcomes[] = {1, 0x400, 2}, kinds[] = {1, 2, 4, 16};
    const P4GameRecoveryModifierDesc decline = {"test.decline", 0, 0, P4_RECOVERY_MULTIPLY, recovery_decline, NULL};
    unsigned eligible_total = 0;
    assert(!p4_game_recovery_native_active());
    initial_source.flags = initial_target.flags = 0;
    for (unsigned i = 0; i < sizeof effects; ++i) {
        row->effectKind = row->spEffectKind = effects[i];
        row->damageClass = (i & 1) ? 1 : 2;
        for (u32 channel = 1; channel <= 2; ++channel)
            for (unsigned o = 0; o < 3; ++o)
                for (unsigned k = 0; k < 4; ++k)
                    for (u32 options = 0; options < 2; ++options) {
                        const Receipt plain = stage_run((u8 *)target_unit, channel, outcomes[o], kinds[k], options);
                        uint32_t handle = 0;
                        assert(p4_game_recovery_register(&decline, &handle) == P4_DAMAGE_OK);
                        recovery_consulted = 0; persona_reads = 0;
                        const Receipt observed = stage_run((u8 *)target_unit, channel, outcomes[o], kinds[k], options);
                        assert(p4_game_recovery_unregister(handle) == P4_DAMAGE_OK);
                        same(&plain, &observed);
                        const unsigned eligible = channel == 1 && effects[i] == 2 && outcomes[o] != 2 && !options;
                        assert(recovery_consulted == eligible && persona_reads == 2u * eligible);
                        if (eligible)
                            assert(recovery_seen.stock == plain.amount && plain.amount > 0 && recovery_seen.skill_id == 10 &&
                                !recovery_seen.resolved && recovery_seen.origin == P4_DAMAGE_ORIGIN_UNKNOWN &&
                                recovery_seen.source_side == P4_DAMAGE_SIDE_PARTY && recovery_seen.source_persona == 0x2a &&
                                recovery_seen.source_persona_level == 31 && recovery_seen.target_id == initial_target.id);
                        eligible_total += eligible;
                    }
    }
    assert(eligible_total == 8 && !p4_game_recovery_native_active());
    /* A registered factor composes once over the delivered heal; nothing else moves. */
    row->effectKind = row->spEffectKind = 2; row->damageClass = 2;
    const Receipt plain = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    const P4GameRecoveryModifierDesc scale = {"test.scale", 0, 0, P4_RECOVERY_MULTIPLY, recovery_scale, NULL};
    uint32_t handle = 0;
    assert(p4_game_recovery_register(&scale, &handle) == P4_DAMAGE_OK);
    recovery_factor = 1.15;
    p4_game_damage_native_hit_begin(10, 0, initial_target.id, 0, 0, 0);
    const Receipt healed = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    p4_game_damage_native_hit_end();
    assert(recovery_seen.resolved && recovery_seen.origin == P4_DAMAGE_ORIGIN_SKILL);
    assert(healed.amount == (s32)((double)plain.amount * 1.15));
    Receipt rest = healed; rest.amount = plain.amount; same(&plain, &rest); /* no RNG or unit change */
    assert(p4_game_recovery_unregister(handle) == P4_DAMAGE_OK);
}
/* Production kind 11 with the authored per-skill semantic bit. It rounds the
 * max-HP fraction first, then truncates Divine Grace; unlike kind 2 it draws
 * no variance and does not enter the formula-only recovery stage. */
static void max_heal_behavior(DatSkillEntry *row)
{
    const DatSkillEntry saved = *row;
    static const u16 maxima[] = {0, 1, 5, 99, 100, 101, 999, 65535};
    static const s16 percentages[] = {25, 50, 22, 42, 1, 100};
    const P4GameRecoveryModifierDesc decline = {"test.percent", 0, 0, P4_RECOVERY_MULTIPLY, recovery_decline, NULL};
    uint32_t handle = 0;
    assert(p4_game_recovery_register(&decline, &handle) == P4_DAMAGE_OK);
    synthetic_max_hp_enabled = 1;
    row->effectKind = 11;
    for (unsigned p = 0; p < sizeof percentages / sizeof percentages[0]; ++p) {
        row->power = percentages[p];
        for (unsigned i = 0; i < sizeof maxima / sizeof maxima[0]; ++i) {
            synthetic_max_hp = maxima[i];
            s32 base = (s32)maxima[i] * percentages[p] / 100;
            if (base < 1) base = 1;
            for (unsigned grace = 0; grace < 2; ++grace) {
                traits = grace ? 8u : 0u;
                for (unsigned on = 0; on < 2; ++on) {
                    max_heal_skill = on ? 10u : 0u;
                    reset(10, 0); recovery_consulted = 0;
                    const s32 actual = datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1);
                    assert(actual == (on && grace ? base * 3 / 2 : base));
                    assert(!rng_calls && !recovery_consulted);
                    reset(10, 0); target_unit->hp = 1;
                    assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1) == actual);
                    reset(10, 0); target_unit->hp = maxima[i];
                    assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1) == actual);
                    reset(10, 0);
                    assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 1, 1) == base);
                    reset(10, 0);
                    assert(!datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 2, 1, 0, 1));
                }
            }
        }
    }
    /* The actual amount consumer must also preserve the expanded ID. Its
     * marker provider is stubbed here; native provenance is tested separately. */
    DatSkillEntry *added = (DatSkillEntry *)(iGpffffb3b8 + 1024u * 40u);
    *added = *row; added->effectKind = 11; added->power = 25;
    synthetic_max_hp = 101; traits = 8;
    for (unsigned marked = 0; marked < 2; ++marked) {
        max_heal_skill = marked ? 1024u : 0u;
        reset(1024, 0); recovery_consulted = 0;
        assert(datCalcSkillAmount(1024, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1) ==
            (marked ? 37 : 25));
        assert(!rng_calls && !recovery_consulted);
    }
    /* The SP channel and an unmarked full heal retain native kind 11. */
    row->spEffectKind = 11; row->spPower = 50; max_heal_skill = 10; traits = 8;
    reset(10, 0);
    assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 2) ==
        datCalcMaxSp(target_unit) / 2);
    assert(p4_game_recovery_unregister(handle) == P4_DAMAGE_OK);
    max_heal_skill = 0; synthetic_max_hp_enabled = 0; traits = 0;
    *row = saved;
}
static void stage_expect(const Receipt *plain, const Receipt *observed, double hard, double severe)
{
    double value = (double)-plain->amount;
    if (hard != 0.0) value *= hard;
    if (severe != 0.0) value *= severe;
    value += 3.0;
    const s32 expected = value < 1.0 ? 1 : value > 32550.0 ? 32550 : (s32)value;
    assert(plain->amount < 0 && observed->amount == -expected);
    Receipt rest = *observed; rest.amount = plain->amount;
    same(plain, &rest); /* the modifiers draw no RNG and touch no unit */
}
static void stage_composition(DatSkillEntry *row)
{
    row->effectKind = row->spEffectKind = 1; row->damageClass = 1;
    initial_source.flags = 0; initial_target.flags = 4;
    const Receipt critical = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_CRITICAL, 0);
    const Receipt normal = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    p4_game_damage_native_hit_begin(10, 1, 2, 1, 0, 0); /* repelled by enemy 2 back to its party source */
    const Receipt reflected = stage_run((u8 *)source_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    p4_game_damage_native_hit_end();
    /* The ailment words are the ones this equation read for the hit. */
    initial_source.flags = 4; initial_target.flags = 0;
    initial_source.bad = 0x2u; initial_target.bad = 0x100000u;
    const Receipt weak = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_WEAK, 0);
    /* Registered out of order: hard mode's factor (load 1) runs before the
     * challenge factor (load 2), and its additive floor after both. */
    const P4GameDamageModifierDesc severe = {"challenge.severe", 0, 2, P4_DAMAGE_MULTIPLY, stage_severe, NULL};
    const P4GameDamageModifierDesc scale = {"hardmode.scale", 0, 1, P4_DAMAGE_MULTIPLY, stage_hard_scale, NULL};
    const P4GameDamageModifierDesc floor_add = {"hardmode.floor", 0, 1, P4_DAMAGE_ADD, stage_hard_floor, NULL};
    const P4GameDamageModifierDesc observe = {"test.observe", 1, 0, P4_DAMAGE_MULTIPLY, stage_decline, NULL};
    uint32_t handles[4];
    assert(p4_game_damage_register(&floor_add, &handles[0]) == P4_DAMAGE_OK);
    assert(p4_game_damage_register(&severe, &handles[1]) == P4_DAMAGE_OK);
    assert(p4_game_damage_register(&scale, &handles[2]) == P4_DAMAGE_OK);
    assert(p4_game_damage_register(&observe, &handles[3]) == P4_DAMAGE_OK);
    Receipt observed = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_WEAK, 0);
    stage_expect(&weak, &observed, 1.2, 1.875);
    assert(stage_seen.source_status == 0x2u && stage_seen.target_status == 0x100000u);
    initial_source.bad = initial_target.bad = 0;
    initial_source.flags = 0; initial_target.flags = 4;
    observed = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_CRITICAL, 0);
    stage_expect(&critical, &observed, 0.0, 0.9375);
    observed = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    stage_expect(&normal, &observed, 0.0, 0.75);
    p4_game_damage_native_hit_begin(10, 1, 2, 1, 0, 0);
    observed = stage_run((u8 *)source_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    p4_game_damage_native_hit_end();
    stage_expect(&reflected, &observed, 1.2, 0.75); /* scaled once, by the side it was aimed at */
    /* An estimate of the same self-delivered hit is same-side: hard mode only. */
    observed = stage_run((u8 *)source_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    stage_expect(&reflected, &observed, 1.2, 0.0);
    for (unsigned i = 0; i < 4; ++i) assert(p4_game_damage_unregister(handles[i]) == P4_DAMAGE_OK);
    initial_source.flags = initial_target.flags = 0;
}
static void offense_composition(DatSkillEntry *row)
{
    row->effectKind = row->spEffectKind = 1; row->damageClass = 2;
    legacy_leaf = actual_leaf = actual_family = 1;
    actual_flags = P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY;
    initial_source.flags = 0; initial_target.flags = 4;
    initial_source.bad = initial_target.bad = 0;
    offense_leaf = 1; source_accessory_fraction = 0.1f;
    /* Retail Boost + Amp and accessory cap; custom tiers join the same cap. */
    traits = 4u | 8u | 16u; offense_flags = 0;
    Receipt retail = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    traits = 4u; offense_flags = P4_OFFENSE_BOOST | P4_OFFENSE_AMP;
    Receipt custom = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    same(&retail, &custom);
    source_accessory_fraction = 0.0f;
    Receipt capped = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    same(&custom, &capped);
    /* A repeated Boost tier is not multiplied twice. */
    traits = 16u; offense_flags = 0;
    retail = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    offense_flags = P4_OFFENSE_BOOST;
    custom = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    same(&retail, &custom);
    /* AI estimation and the native resolution bracket calculate identically,
     * but the latter is a resolved calculation, not packet commit. */
    const P4GameDamageModifierDesc observe = {"test.observe", 0, 0, P4_DAMAGE_MULTIPLY, stage_decline, NULL};
    uint32_t handle;
    assert(p4_game_damage_register(&observe, &handle) == P4_DAMAGE_OK);
    stage_consulted = offense_calls = 0;
    retail = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    assert(stage_consulted == 1 && offense_calls == 1 && !stage_seen.resolved);
    p4_game_damage_native_hit_begin(10, 0, initial_source.id, 0, 0, 0);
    custom = stage_run((u8 *)target_unit, 1, 1, P4_DAMAGE_HIT_NORMAL, 0);
    p4_game_damage_native_hit_end();
    assert(stage_seen.resolved && offense_calls == 2);
    same(&retail, &custom);
    assert(p4_game_damage_unregister(handle) == P4_DAMAGE_OK);
    /* SP, items, fixed and scripted-500 amounts never consume the new tier. */
    offense_calls = 0;
    (void)stage_run((u8 *)target_unit, 2, 1, 1, 0);
    (void)stage_run((u8 *)target_unit, 1, 1, 1, 1);
    (void)stage_run((u8 *)target_unit, 1, 1, 16, 0);
    row->effectKind = 5;
    (void)stage_run((u8 *)target_unit, 1, 1, 1, 0);
    assert(!offense_calls);
    /* Legacy Hama/Mudo checks cannot add HP damage for either leaf. */
    traits = offense_flags = 0; row->effectKind = 6;
    for (u32 leaf = 6; leaf <= 7; ++leaf) {
        legacy_leaf = leaf;
        requested_skill = 0;
        retail = stage_run((u8 *)target_unit, 1, 1, 1, 0);
        requested_skill = leaf == 6 ? 0x21fu : 0x220u;
        custom = stage_run((u8 *)target_unit, 1, 1, 1, 0);
        same(&retail, &custom);
    }
    requested_skill = 0; legacy_leaf = offense_leaf = 6;
    offense_flags = P4_OFFENSE_BOOST | P4_OFFENSE_AMP;
    custom = stage_run((u8 *)target_unit, 1, 1, 1, 0);
    const u32 roll = (0x12345678u * 1664525u + 1013904223u) % 11u + 95u;
    assert(custom.amount == -(s32)(93u * roll / 100u));
    /* Full-width leaf on a custom percent damage channel still composes. */
    actual_leaf = offense_leaf = 65536u; actual_family = 1;
    reset(10, 1); offense_calls = 0;
    P4GameActionFrame wide = action_frame(10, P4_ACTION_COMPONENT_DAMAGE, 0);
    wide.element.channel_id = 29;
    assert(p4_game_elements_native_amount(10, source_unit, target_unit, 1, 1, 1, 0, 1, &wide, NULL) ==
        -(s32)(93u * roll / 100u));
    assert(offense_calls == 1);
    offense_flags = traits = 0; source_accessory_fraction = 0.1f;
}
static void offense_policy(DatSkillEntry *row)
{
    static int owner, competitor;
    const P4GameOffensePolicy hard = {1.20f, 1.30f, 1.55f};
    const P4GameOffensePolicy other = {1.1f, 1.4f, 1.8f};
    const P4GameOffensePolicy invalid = {NAN, 1.3f, 1.55f};
    float boost, amp, cap;
    p4_game_offense_policy_values(&boost, &amp, &cap);
    assert(boost == 1.25f && amp == 1.5f && cap == 1.875f);
    assert(p4_game_offense_policy_enable(&owner, &invalid) == P4_DAMAGE_INVALID);
    assert(p4_game_offense_policy_enable(&owner, &hard) == P4_DAMAGE_OK);
    assert(p4_game_offense_policy_enable(&competitor, &other) == P4_DAMAGE_BUSY);
    p4_game_offense_policy_disable(&competitor);
    p4_game_offense_policy_values(&boost, &amp, &cap);
    assert(boost == hard.boost && amp == hard.amp && cap == hard.cap);

    row->effectKind = row->spEffectKind = 6; row->damageClass = 2;
    legacy_leaf = actual_leaf = actual_family = offense_leaf = 1;
    initial_source.flags = 0; initial_target.flags = 4;
    initial_source.bad = initial_target.bad = 0;
    traits = 0; requested_skill = 0;
    const u32 roll = (0x12345678u * 1664525u + 1013904223u) % 11u + 95u;
    offense_flags = P4_OFFENSE_BOOST;
    Receipt estimate = stage_run((u8 *)target_unit, 1, 1, 1, 0);
    assert(estimate.amount == -(s32)(60u * roll / 100u));
    offense_flags = P4_OFFENSE_AMP;
    assert(stage_run((u8 *)target_unit, 1, 1, 1, 0).amount == -(s32)(65u * roll / 100u));
    offense_flags = P4_OFFENSE_BOOST | P4_OFFENSE_AMP;
    estimate = stage_run((u8 *)target_unit, 1, 1, 1, 0);
    assert(estimate.amount == -(s32)(77u * roll / 100u));
    p4_game_damage_native_hit_begin(10, 0, initial_source.id, 0, 0, 0);
    Receipt resolved = stage_run((u8 *)target_unit, 1, 1, 1, 0);
    p4_game_damage_native_hit_end();
    same(&estimate, &resolved);
    traits = 4u; source_accessory_fraction = 0.1f;
    assert(stage_run((u8 *)target_unit, 1, 1, 1, 0).amount == estimate.amount);
    offense_flags = P4_OFFENSE_BOOST;
    assert(stage_run((u8 *)target_unit, 1, 1, 1, 0).amount == -(s32)(66u * roll / 100u));
    /* Equipment Boost and registry Boost are one tier. */
    traits = 16u; offense_flags = 0;
    Receipt equip = stage_run((u8 *)target_unit, 1, 1, 1, 0);
    offense_flags = P4_OFFENSE_BOOST;
    Receipt equip_and_registry = stage_run((u8 *)target_unit, 1, 1, 1, 0);
    same(&equip, &equip_and_registry);
    Receipt sp_hard = stage_run((u8 *)target_unit, 2, 1, 1, 0);
    traits = offense_flags = 0;
    for (u32 leaf = 6; leaf <= 7; ++leaf) {
        legacy_leaf = leaf;
        requested_skill = 0;
        Receipt no_legacy = stage_run((u8 *)target_unit, 1, 1, 1, 0);
        requested_skill = leaf == 6 ? 0x21fu : 0x220u;
        Receipt with_legacy = stage_run((u8 *)target_unit, 1, 1, 1, 0);
        same(&no_legacy, &with_legacy);
    }
    legacy_leaf = 1; requested_skill = 0;
    traits = 16u; offense_flags = P4_OFFENSE_BOOST;
    p4_game_offense_policy_disable(&owner);
    Receipt sp_retail = stage_run((u8 *)target_unit, 2, 1, 1, 0);
    same(&sp_hard, &sp_retail);
    p4_game_offense_policy_values(&boost, &amp, &cap);
    assert(boost == 1.25f && amp == 1.5f && cap == 1.875f);
    assert(p4_game_offense_policy_enable(&competitor, &other) == P4_DAMAGE_OK);
    p4_game_offense_policy_disable(&competitor);
    traits = offense_flags = 0; source_accessory_fraction = 0.1f;
}
static void formulas(void)
{
    for (u32 enemy = 0; enemy < 2; ++enemy) {
        initial_source.flags = enemy ? 4 : 0;
        for (u32 kind = 1; kind < 11; ++kind) {
            const s32 parameter = kind == 8 || kind == 10 ? 0x80000 : 1;
            reset(10, 0);
            const Receipt baseline = receipt(datScriptRunCalc(kind, (u16 *)source_unit, (u16 *)target_unit, 10, parameter));
            reset(10, 1);
            const Receipt actual = receipt(datScriptRunCalc(kind, (u16 *)source_unit, (u16 *)target_unit, 10, parameter));
            same(&baseline, &actual);
            assert(primary_calls == (kind == 1 || kind == 2 || kind == 9));
            assert(rider_calls == (kind == 8 || kind == 10));
        }
    }
    initial_source.flags = 0;
}
static int initialize(void)
{
    const size_t size = 0x20000;
#ifdef _WIN32
    u8 *arena = VirtualAlloc((void *)(uintptr_t)0x20000000u, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    u8 *arena = mmap((void *)(uintptr_t)0x20000000u, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (arena == MAP_FAILED) arena = NULL;
#endif
    if (!arena || (uintptr_t)arena > UINT32_MAX - size) return 77;
    iGpffffb3b8 = DAT_007644A8 = arena; iGpffffb3c4 = arena + 0x10000; DAT_0076449c = arena + 0x18000;
    golden_units = (DatUnit *)(arena + 0x1e000);
    assert(((uintptr_t)iGpffffb3b8 & 15u) == 0);
    for (unsigned i = 0; i < 190; ++i) level_factors[i] = 1.0f + i * 0.001f;
    for (unsigned i = 0; i < 32; ++i) level_steps[i] = 1.0f;
    for (unsigned i = 0; i < 10; ++i) tier_factors[i] = (s16)(i + 2);
    for (unsigned i = 0; i < 21; ++i) extra_factors[i] = (s16)(i + 3);
    ((BtlBattleState *)DAT_0076449c)->partyActionCount = 2;
    ((BtlBattleState *)DAT_0076449c)->escapeCount = 3;
    initial_source = (DatUnit){.id = 1, .level = 35, .hp = 250, .sp = 80};
    initial_target = (DatUnit){.id = 2, .level = 30, .hp = 240, .sp = 70};
    static DatUnit source, target; source_unit = &source; target_unit = &target;
    source_word = 100; target_word = 125; actual_flags = P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY;
    return 0;
}
/* Ignore Resist (offensive-effect flag 4): a weapon attack of a carrier reads a
 * plain Resist as neutral; weakness and every non-carrier or non-weapon hit keep
 * the word, and the helper never touches Null/Repel/Drain. */
static s32 resisted_hit(u32 word, u32 flags, int weapon)
{
    reset(10, 1);
    target_word = word; offense_flags = flags; offense_leaf = 19;
    if (weapon) DAT_007644A8[10 * 40] |= 2u; else DAT_007644A8[10 * 40] &= (u8)~2u;
    return datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1);
}
static void ignore_resist(DatSkillEntry *row)
{
    const DatSkillEntry saved = *row;
    const u32 saved_leaf = actual_leaf, saved_flags = actual_flags, saved_family = actual_family, saved_legacy = legacy_leaf;
    row->effectKind = 1; row->damageClass = 1;
    legacy_leaf = 0; actual_leaf = 19; actual_family = 0; traits = 0;
    actual_flags = P4_ELEMENT_PHYSICAL | P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY;
    initial_source.flags = 0; initial_target.flags = 4;
    const u32 resist = P4_AFF_RESIST | 50u, weak = P4_AFF_WEAK | 125u;
    const s32 neutral = resisted_hit(100, 0, 1), resisted = resisted_hit(resist, 0, 1);
    assert(neutral < resisted && resisted < -1); /* amounts are negative HP: the resisted hit is smaller */
    assert(resisted_hit(resist, P4_OFFENSE_IGNORE_RESIST, 1) == neutral);
    assert(resisted_hit(resist, P4_OFFENSE_IGNORE_RESIST | P4_OFFENSE_BOOST, 1) !=
        resisted_hit(resist, P4_OFFENSE_BOOST, 1)); /* a row may carry Boost and the flag together */
    assert(resisted_hit(resist, P4_OFFENSE_BOOST | P4_OFFENSE_AMP, 1) > resisted_hit(100, P4_OFFENSE_BOOST | P4_OFFENSE_AMP, 1)); /* Boost/Amp alone never lift Resist */
    assert(resisted_hit(resist, P4_OFFENSE_IGNORE_RESIST, 0) == resisted_hit(resist, 0, 0)); /* not a weapon attack */
    assert(resisted_hit(weak, P4_OFFENSE_IGNORE_RESIST, 1) == resisted_hit(weak, 0, 1)); /* weakness unchanged */
    assert(resisted_hit(100, P4_OFFENSE_IGNORE_RESIST, 1) == neutral); /* neutral unchanged */
    assert(p4_game_affinity_ignore_resist(resist) == 100u);
    assert(p4_game_affinity_ignore_resist(P4_AFF_RESIST | P4_AFF_NULL | 50u) == (P4_AFF_RESIST | P4_AFF_NULL | 50u));
    assert(p4_game_affinity_ignore_resist(P4_AFF_RESIST | P4_AFF_REPEL | 50u) == (P4_AFF_RESIST | P4_AFF_REPEL | 50u));
    assert(p4_game_affinity_ignore_resist(P4_AFF_RESIST | P4_AFF_DRAIN | 50u) == (P4_AFF_RESIST | P4_AFF_DRAIN | 50u));
    assert(p4_game_affinity_ignore_resist(weak) == weak && p4_game_affinity_ignore_resist(100u) == 100u);
    *row = saved; actual_leaf = saved_leaf; actual_flags = saved_flags; actual_family = saved_family; legacy_leaf = saved_legacy;
    offense_flags = 0; traits = 0;
}
/* Consume a row exported by the real derived-table boot fixture. */
static void composed_drain(const char *path, const char *choice)
{
    DatSkillEntry *drain = (DatSkillEntry *)(iGpffffb3b8 + 0x65 * 40);
    FILE *input = fopen(path, "rb");
    assert(input && fread(drain, 1, sizeof *drain, input) == sizeof *drain);
    assert(fgetc(input) == EOF && !fclose(input));
    assert(!strcmp(choice, "on") || !strcmp(choice, "off"));
    const s32 power = !strcmp(choice, "on") ? 35 : 30;
    assert(drain->effectKind == 13 && drain->power == power && drain->costPercent == 3);
    static const u16 target_hp[] = {0, 20, 30, 35, 240};
    for (unsigned enemy_source = 0; enemy_source < 2; ++enemy_source) {
        for (unsigned i = 0; i < sizeof target_hp / sizeof target_hp[0]; ++i) {
            reset(0x65, 1);
            source_unit->flags = enemy_source ? 4 : 0;
            target_unit->flags = enemy_source ? 0 : 4;
            target_unit->hp = target_hp[i];
            const s32 expected = target_hp[i] < power ? target_hp[i] : power;
            assert(datCalcSkillAmount(0x65, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1) == -expected);
            assert(!rng_calls && !primary_calls && !rider_calls && !actual_affinities);
        }
    }
    printf("game_elements_amount: composed Life Drain %s passed\n", choice);
}
/* Golden mode: the equations of P4G.exe (FUN_004998e0 / FUN_00499f70), written out again here from the exe's float operations (docs/golden_mode/specs/re/
 * damage-formulas-golden-vs-ps2.md). The harness inputs: attack = 30 + level + 3 * stat index, defense = 36 + target level, armor = 24 + target level, Attack's power the
 * weapon's 40 + source level, the target affinity 125 percent, the level-difference table and the tier bonus the harness tables. */
static s32 golden_expected(int magic, int flag2, int enemy_source)
{
    const f32 ls = (f32)initial_source.level, lt = (f32)initial_target.level;
    const f32 attack = 30.0f + ls + 3.0f * (magic ? 1.0f : 0.0f), defense = 30.0f + lt + 6.0f, armor = 20.0f + lt + 4.0f;
    const f32 power = flag2 ? 40.0f + ls : (f32)((DatSkillEntry *)(iGpffffb3b8 + 10 * 40))->power;
    const f32 affinity = 125.0f / 100.0f;
    const int diff = (int)initial_source.level - (int)initial_target.level;
    const f32 level = level_factors[(!((initial_source.flags & 4u) && (traits & 1u)) && !((initial_target.flags & 4u) && (traits & 1u)) ? 0x1f : 0x5e) + diff];
    const f32 tier = (f32)tier_factors[(30 + initial_source.level + 3) / 10 > 9 ? 9 : (30 + initial_source.level + 3) / 10];
    f32 root, value;
    if (!enemy_source) {
        root = sqrtf((attack / 5.0f) * (((flag2 ? power * 0.5f * 30.0f : power * 30.0f)) / ((defense + defense) * 5.0f)));
        return (s32)(affinity * (root * 10.0f));
    }
    root = sqrtf((attack / 5.0f) * ((power * 30.0f) / (((defense + defense) + armor * (magic ? 0.25f : flag2 ? 0.125f : 0.25f)) * 0.8f * 5.0f)));
    if (magic) {
        value = ((level * root * 10.0f + tier) - 30.0f);
        if (value <= 0.0f) value = 1.0f;
        return (s32)(affinity * (value + value));
    }
    if (flag2) return (s32)(level * ((affinity * root) * 10.0f));
    value = level * root * 10.0f - 30.0f;
    if (value <= 0.0f) value = 1.0f;
    return (s32)(affinity * (value * 1.8f));
}
/* The tail of the amount equation in both modes, written out again from P4G.exe FUN_00493180 (Golden) and the PS2 body: attack = factor * buff, the hit-kind-2 constant, the
 * status chain, the cap, the RNG variance. The harness: no buff, no guard, no element boost, the equation's own result as the base. */
static s32 tail_expected(s32 base, int golden, int enemy_source, u16 hit_kind, u32 source_bad, u32 target_bad)
{
    f32 attack = 1.0f, defense = 1.0f, status = 1.0f, passive = 1.0f;
    s32 work, damage;
    if (golden) attack = (enemy_source ? test_taken : test_given) * attack;
    if (hit_kind == 2) attack *= golden ? 1.2f : enemy_source ? fGpffff80bc : fGpffff82c8;
    if (target_bad & 0x100000) status *= golden ? 1.2f : 1.25f;
    if (source_bad & 0x20) status *= golden ? 0.7f : 0.5f;          /* the harness skill is physical */
    if (source_bad & 2) status *= 2.0f;
    if (target_bad & 0x40) status *= golden ? 1.2f : 1.5f; else if (target_bad & 2) status *= 2.0f;
    work = (s32)(passive * (status * (defense * ((f32)base * attack))));
    if (work > (golden ? 99999 : 31000)) work = golden ? 99999 : 31000; else if (work <= 0) work = 1;
    rng_state = rng_state * 1664525u + 1013904223u;
    damage = (s32)((u32)(work * (rng_state % 11U + 95U)) / 100U);
    return -(damage <= 0 ? 1 : damage);
}
static void golden_tail(void)
{
    static const f32 factors[] = {1.0f, 1.6f, 0.5f, 2.0f, 0.8f};
    static const u32 target_bads[] = {0, 0x100000, 0x40, 0x100000 | 0x40, 2, 0x100000 | 2}, source_bads[] = {0, 0x20, 2, 0x22};
    DatSkillEntry *row = (DatSkillEntry *)(iGpffffb3b8 + 10 * 40);
    const DatSkillEntry saved = *row;
    unsigned cases = 0, golden_differs = 0;
    row->effectKind = 1; row->damageClass = 1; row->power = 120;
    traits = 0; legacy_leaf = 0; actual_leaf = UINT32_MAX; actual_family = 0;
    actual_flags = P4_ELEMENT_PHYSICAL | P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY;
    for (unsigned mode = 0; mode < 2; ++mode) {
        test_game_mode = mode ? P4_GAME_MODE_GOLDEN : P4_GAME_MODE_PS2;
        for (unsigned enemy_source = 0; enemy_source < 2; ++enemy_source) {
            for (unsigned fi = 0; fi < sizeof factors / sizeof factors[0]; ++fi) {
                for (u16 hit_kind = 1; hit_kind <= 2; ++hit_kind) {
                    for (unsigned t = 0; t < sizeof target_bads / sizeof target_bads[0]; ++t) {
                        for (unsigned b = 0; b < sizeof source_bads / sizeof source_bads[0]; ++b) {
                            s32 base, got, want, other;
                            initial_source.flags = enemy_source ? 4 : 0; initial_target.flags = enemy_source ? 0 : 4;
                            initial_source.bad = source_bads[b]; initial_target.bad = target_bads[t];
                            test_taken = test_given = factors[fi];
                            reset(10, 1);
                            base = datScriptRunCalc(1, (u16 *)source_unit, (u16 *)target_unit, 10, 1);
                            reset(10, 1);
                            got = datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, hit_kind, 0, 1);
                            reset(10, 1);
                            want = tail_expected(base < 1 ? 1 : base, (int)mode, (int)enemy_source, hit_kind, source_bads[b], target_bads[t]);
                            assert(got == want);
                            /* the other mode differs only where the constants differ */
                            test_game_mode = mode ? P4_GAME_MODE_PS2 : P4_GAME_MODE_GOLDEN;
                            reset(10, 1);
                            other = datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, hit_kind, 0, 1);
                            test_game_mode = mode ? P4_GAME_MODE_GOLDEN : P4_GAME_MODE_PS2;
                            golden_differs += other != got;
                            ++cases;
                        }
                    }
                }
            }
        }
    }
    assert(cases == 2u * 2u * 5u * 2u * 6u * 4u && golden_differs > 0);
    /* a factor of 1.0 with no status and hit kind 1 is the PS2 body's number in Golden mode too (the equation base aside: same equation inputs, so only the tail could differ) */
    test_taken = test_given = 1.0f; initial_source.bad = initial_target.bad = 0;
    *row = saved; traits = 0;
    initial_source.flags = 0; initial_target.flags = 0; test_game_mode = P4_GAME_MODE_PS2;
}
static void golden_formulas(void)
{
    u8 *flags = iGpffffb3b8 + 10 * 40;
    const u8 saved_flags = *flags;
    s32 ps2_flag2_enemy = 0, golden_flag2_enemy = 0;
    for (unsigned magic = 0; magic < 2; ++magic) {
        for (unsigned flag2 = 0; flag2 < (magic ? 1u : 2u); ++flag2) {
            for (unsigned enemy_source = 0; enemy_source < 2; ++enemy_source) {
                *flags = (u8)(flag2 ? saved_flags | 2u : saved_flags & ~2u);
                initial_source.flags = enemy_source ? 4 : 0; initial_target.flags = enemy_source ? 0 : 4;
                s32 amounts[2];
                for (unsigned mode = 0; mode < 2; ++mode) {
                    test_game_mode = mode ? P4_GAME_MODE_GOLDEN : P4_GAME_MODE_PS2;
                    reset(10, 1);
                    amounts[mode] = datScriptRunCalc(magic ? 2 : 1, (u16 *)source_unit, (u16 *)target_unit, 10, 1);
                }
                assert(amounts[1] == golden_expected((int)magic, (int)flag2, (int)enemy_source));
                if (!magic && flag2 && enemy_source) { ps2_flag2_enemy = amounts[0]; golden_flag2_enemy = amounts[1]; }
            }
        }
    }
    /* Attack of an enemy: the PS2 body multiplies by fGpffff82c0, Golden's does not. */
    assert(golden_flag2_enemy != ps2_flag2_enemy);
    *flags = saved_flags; test_game_mode = P4_GAME_MODE_PS2;
    initial_source.flags = 0; initial_target.flags = 0;
}
int main(int argc, char **argv)
{
    int result = initialize(); if (result) return result;
    if (argc == 4 && !strcmp(argv[1], "--drain-row")) {
        composed_drain(argv[2], argv[3]);
        return 0;
    }
    if (argc != 1) return 2;
    DatSkillEntry *row = (DatSkillEntry *)(iGpffffb3b8 + 10 * 40);
    row->power = 43; row->spPower = 17; row->accuracy = 90; row->field19 = 60; row->critRate = 25; row->damageClass = 1;
    static const u8 effects[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    for (u32 leaf = 0; leaf < 5; ++leaf) {
        legacy_leaf = actual_leaf = actual_family = leaf;
        actual_flags = P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY | (leaf ? 0 : P4_ELEMENT_PHYSICAL);
        for (unsigned modifier = 0; modifier < 2; ++modifier) {
            traits = modifier ? 255u : 0;
            initial_source.bad = modifier ? 0x22 : 0; initial_target.bad = modifier ? 0x100040 : 0;
            for (unsigned i = 0; i < sizeof effects; ++i) {
                row->effectKind = row->spEffectKind = effects[i];
                row->damageClass = (i & 1) ? 1 : 2;
                for (u32 channel = 1; channel <= 2; ++channel) {
                    amount_case(10, channel, 1, 0); amount_case(10, channel, 0x400, 0); amount_case(10, channel, 2, 1);
                }
            }
        }
    }
    traits = 0; initial_source.bad = initial_target.bad = 0;
    legacy_leaf = 0; actual_leaf = UINT32_MAX; actual_family = 0;
    actual_flags = P4_ELEMENT_PHYSICAL | P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY;
    row->damageClass = 1; row->effectKind = row->spEffectKind = 1;
    split_damage(row);
    amount_case(10, 1, 1, 0); /* SemanticMAX never becomes a packed legacy element. */
    legacy_leaf = 1; actual_leaf = 65536; actual_family = 1; actual_flags = P4_ELEMENT_OFFENSIVE | P4_ELEMENT_AFFINITY;
    row->damageClass = 2; amount_case(10, 1, 1, 0);
    legacy_leaf = actual_leaf = actual_family = 6;
    row->effectKind = 1; row->damageClass = 2; formulas();
    golden_formulas();
    golden_tail();
    reset(10, 1);
    P4GameActionFrame frame = action_frame(10, P4_ACTION_COMPONENT_DAMAGE, 0);
    P4GameAffinityQuery neutral = {P4_AFFINITY_QUERY_PROVIDED, 100};
    const s32 neutral_amount = p4_game_elements_native_amount(10, source_unit, target_unit, 1, 1, 1, 1, 1, &frame, &neutral);
    assert(provided_affinities == 1 && !actual_affinities && !target_reads && !primary_calls);
    reset(10, 1); target_word = 100;
    assert(p4_game_elements_native_amount(10, source_unit, target_unit, 1, 1, 1, 1, 1, &frame, NULL) == neutral_amount);
    D_00881460[0] = (u16 *)source_unit; D_00881464[0] = (u16 *)target_unit;
    provided_affinities = actual_affinities = 0;
    assert(p4_game_elements_calculation_float(11, 0, &frame, &neutral) == 1.0f);
    assert(actual_affinities == 1 && !provided_affinities); /* Policy never leaks to source term11. */
    row->effectKind = 5; reset(10, 1);
    assert(datCalcSkillAmount(10, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1) == row->power);
    assert(!primary_calls && !rider_calls && !actual_affinities && skill_uses == 1); /* Fixed amount never consumes a leaf. */
    /* Life Drain's approved 35 HP is a fixed kind-13 amount, not formula
     * damage. A nearly empty target must not supply more HP than it has,
     * regardless of which side uses the skill. The row and units are synthetic. */
    {
        DatSkillEntry *drain = (DatSkillEntry *)(iGpffffb3b8 + 0x65 * 40);
        static const u16 target_hp[] = {0, 20, 35, 240};
        drain->effectKind = 13;
        drain->power = 35;
        for (unsigned enemy_source = 0; enemy_source < 2; ++enemy_source) {
            for (unsigned i = 0; i < sizeof target_hp / sizeof target_hp[0]; ++i) {
                reset(0x65, 1);
                source_unit->flags = enemy_source ? 4 : 0;
                target_unit->flags = enemy_source ? 0 : 4;
                target_unit->hp = target_hp[i];
                const s32 expected = target_hp[i] < 35 ? target_hp[i] : 35;
                assert(datCalcSkillAmount(0x65, (u8 *)source_unit, (u8 *)target_unit, 1, 1, 1, 0, 1) == -expected);
                assert(!rng_calls && !primary_calls && !rider_calls && !actual_affinities);
            }
        }
    }
    memcpy(iGpffffb3b8 + 1024 * 40, row, 40); ((DatSkillEntry *)(iGpffffb3b8 + 1024 * 40))->effectKind = 1;
    amount_case(1024, 1, 1, 0);
    {
        const DatSkillEntry saved = *row;
        stage_parity(row);
        stage_composition(row);
        recovery_parity(row);
        max_heal_behavior(row);
        offense_composition(row);
        offense_policy(row);
        ignore_resist(row);
        *row = saved;
    }
    {
        static const u32 flags[] = {0, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x1e00, 0x80001000u};
        DatUnit *caller = source_unit;
        golden_enabled = 1;
        row->effectKind = 1; row->damageClass = 1;
        for (size_t i = 0; i < sizeof flags / sizeof flags[0]; ++i) {
            golden_flags = flags[i];
            const u32 selector = (golden_flags >> 9) & 15u;
            source_unit = selector ? &golden_units[selector - 1] : caller;
            reset(10, 1); golden_lookups = golden_selected = 0;
            (void)datCalcSkillAmount(10, (u8 *)caller, (u8 *)target_unit, 1, 1, 1, 0, 1);
            assert(golden_lookups == (unsigned)(selector != 0) && golden_selected == selector);
        }
        golden_enabled = golden_flags = 0; source_unit = caller;
    }
    expecting_failure = 1; failed_line = 0;
    if (!setjmp(failure)) { frame.skill_id = 11; p4_game_elements_native_amount(10, source_unit, target_unit, 1, 1, 1, 0, 1, &frame, NULL); assert(0); }
    assert(failed_line == 0xf000);
    reset(10, 0); failed_line = 0;
    if (!setjmp(failure)) { datScriptRunCalc(0, (u16 *)source_unit, (u16 *)target_unit, 10, 1); assert(0); }
    assert(failed_line == 0x82 && !(D_00881474[0] & 1) && D_0088146C[0] == 10);
    puts("game_elements_amount: actual canonical HP/SP equations, ten formulas, state/RNG parity, full-width frames, exact target policy and the final-damage and recovery stages passed (engine/source probes; not native admission)");
    return 0;
}
