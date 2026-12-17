#ifndef P4PC_ANIM_KIT_HOOKS_H
#define P4PC_ANIM_KIT_HOOKS_H
/* The mirror hooks of the animation kits (include/p4pc/mod_anim_kit.h, docs/modding/animations.md): the declarations the
 * decomp units that call them see, without the package API. Game thread; arguments are guest addresses and scalars. */
#include <stdint.h>

/* 1 once a frozen kit table with at least one kit exists; one load on every hooked path. */
extern int p4_anim_kits_on;
/* mdlAttachWeaponModelSlots ran for the party model at guest address `model` with `item` equipped. */
void p4_anim_kit_apply(uint32_t model, uint32_t item);
/* mdlPrepareModel finished loading (or mdlCloneModelObject copied) the model at guest address `model`: a party model takes the kit of the
 * weapon its character holds now. */
void p4_anim_kit_ready(uint32_t model);
/* The kind byte (party row +0x14A) of party member `unit` as the retail table holds it, for the one reader that is gameplay
 * (datCalcRollSupportSkillHit): `kind` is what that reader found there, returned when no kit changed the byte. */
uint32_t p4_anim_kit_gameplay_kind(uint32_t unit, uint32_t kind);
/* btlUnitInitFromRecord located the battle party row of `unit` at guest address `row`. */
void p4_anim_kit_row(uint32_t unit, uint32_t row);
/* A mod changed the equipment of party member `unit` while its models exist (equipment_native.c, outside battle): the live party models
 * of that member run the weapon setup again (detach the weapon slots, mdlRunSetupCallback, as the Camp equipment menu does for a cached
 * party model), so the weapon prop and the kit of the new weapon class are on the model a field walk or the next battle uses. */
void p4_anim_kit_equipment_changed(uint32_t unit);
/* mdlDispatchAnimTableRelease is about to drop the last reference of the animation table at guest address `table`. */
void p4_anim_kit_table_release(uint32_t table);

#endif
