/* Declared ids versus the ids a running game uses (docs/golden_mode/README.md "Mods in Golden mode").
 *
 * A mod writes the ids of the things it adds the same way in both games ("declared" ids: mod.ini, table XML,
 * data files). PS2 mode uses them as they are. Golden mode already owns item ids 1536..2559, so there an item a
 * mod declares at 1536 or above is registered at declared + 1024 (a bijection into 2560..P4_ITEM_MAX_ID that
 * cannot collide with Golden's rows, with another mod's items, or with a mod's own). Skills, enemies and personas
 * are not shifted: Golden's own extra ones sit at skills 576..623 and enemies 336..367 (no personas), and a mod
 * that adds those uses ids above them (or gets the registry's collision refusal). Scripts see the ids the game
 * uses (p4.data rows, events); p4.game.item_id(declared) converts a literal. */
#ifndef P4PC_MOD_IDS_H
#define P4PC_MOD_IDS_H
#include <stdint.h>
#include "p4pc/game_items_native.h"
#include "p4pc/game_mode.h"

#define P4_MOD_ITEM_GOLDEN_SHIFT 1024u
/* The id the running game registers for a declared item id; 0 when it cannot be represented in Golden mode
 * (declared id above P4_ITEM_MAX_ID - shift). Ids below the retail count (the disc's own items) never move. */
#if defined(P4_TABLE_XML_CHECK) || defined(P4_DATA_EDIT_CHECK)
/* The p4mod check tools decode a package's files in no game mode: declared ids are what they check. */
static inline int p4_mod_item_port_id(uint32_t declared, uint32_t *port) { *port = declared; return 1; }
#else
static inline int p4_mod_item_port_id(uint32_t declared, uint32_t *port)
{
    if (declared < P4_ITEM_RETAIL_COUNT || p4_game_mode() != P4_GAME_MODE_GOLDEN) { *port = declared; return 1; }
    if (declared > P4_ITEM_MAX_ID - P4_MOD_ITEM_GOLDEN_SHIFT) return 0;
    *port = declared + P4_MOD_ITEM_GOLDEN_SHIFT;
    return 1;
}
#endif
#endif
