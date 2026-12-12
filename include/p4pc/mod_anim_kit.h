#ifndef P4PC_MOD_ANIM_KIT_H
#define P4PC_MOD_ANIM_KIT_H
/* Borrowed animation sets ([resource-animation owner:key], docs/modding/animations.md).
 *
 * A kit is one party member's animation set re-expressed on another's skeleton (Yu holding a fan moves like Yukiko), its
 * donor's MODEL.TBL timing row and the weapon grip, selected by the equipped weapon's item id. Early CPU preparation cooks
 * each declaration from the player's own disc (and, for a Golden donor, their Golden install) into the user data
 * directory's model cache; the runtime phase freezes the kit table the model setup callback (mdlAttachWeaponModelSlots),
 * the battle unit initializer (btlUnitInitFromRecord) and the animation table release consult. Nothing a kit holds is
 * shipped. With no declaration p4_anim_kits_on is 0 and every one of those paths is the retail one. */
#include <stddef.h>
#include <stdint.h>
#include "p4pc/anim_kit_hooks.h"
#include "p4pc/packages.h"

#define P4_RESOURCES_ANIMATIONS_HANDLER "game-resources.animations"
extern const P4PackageHandler p4_resources_animations_boot_provider;
/* Whether the [resource-animation] declaration `key` (owner:name) can be cooked from this player's inputs (data.luau's p4.data.kit). */
int p4_anim_kit_probe(const char *key);

typedef struct P4AnimKit P4AnimKit;
/* The kit of the latest selected declaration for party member `unit` holding item `item`, or NULL. */
const P4AnimKit *p4_anim_kit_for(uint32_t unit, uint32_t item);
const uint8_t *p4_anim_kit_blob(const P4AnimKit *kit, size_t *size);
const char *p4_anim_kit_name(const P4AnimKit *kit);
uint32_t p4_anim_kit_count(void);
/* 1 when any kit is declared for party member `unit`. */
int p4_anim_kits_unit(uint32_t unit);

/* Game/context thread only, after the core has quiesced model users. Releases the table and every parked animation. */
void p4_anim_kits_session_end(void);

#endif
