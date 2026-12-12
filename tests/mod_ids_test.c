/* Declared item ids versus the ids the running game registers (include/p4pc/mod_ids.h). */
#include "p4pc/mod_ids.h"
#include <assert.h>
#include <stdio.h>

static P4GameMode mode = P4_GAME_MODE_PS2;
P4GameMode p4_game_mode(void) { return mode; }

int main(void)
{
    uint32_t port = 0;
    /* PS2: identity for every declared id, including the top of the range. */
    for (uint32_t id = 0; id <= P4_ITEM_MAX_ID; id += 7) assert(p4_mod_item_port_id(id, &port) && port == id);
    assert(p4_mod_item_port_id(P4_ITEM_MAX_ID, &port) && port == P4_ITEM_MAX_ID);
    mode = P4_GAME_MODE_GOLDEN;
    /* Golden: the disc's own items never move; a mod's item (declared 1536 or above) sits 1024 higher. */
    for (uint32_t id = 0; id < P4_ITEM_RETAIL_COUNT; ++id) assert(p4_mod_item_port_id(id, &port) && port == id);
    assert(p4_mod_item_port_id(1536, &port) && port == 2560);
    assert(p4_mod_item_port_id(1700, &port) && port == 2724);
    assert(p4_mod_item_port_id(1728, &port) && port == 2752);
    assert(p4_mod_item_port_id(2048, &port) && port == 3072);
    /* Never inside Golden's own 1536..2559 rows, and a bijection (no two declared ids share a port id). */
    uint32_t previous = 0;
    for (uint32_t id = P4_ITEM_RETAIL_COUNT; id <= P4_ITEM_MAX_ID - P4_MOD_ITEM_GOLDEN_SHIFT; ++id) {
        assert(p4_mod_item_port_id(id, &port) && port >= 2560 && port <= P4_ITEM_MAX_ID && port == id + 1024u);
        assert(id == P4_ITEM_RETAIL_COUNT || port == previous + 1);
        previous = port;
    }
    /* The declared range ends where the game's ends: above it Golden cannot represent the id. */
    assert(!p4_mod_item_port_id(P4_ITEM_MAX_ID - P4_MOD_ITEM_GOLDEN_SHIFT + 1, &port));
    assert(!p4_mod_item_port_id(P4_ITEM_MAX_ID, &port));
    puts("mod_ids: PS2 identity; Golden item shift +1024 above the disc's items; bijection into 2560..32765");
    return 0;
}
