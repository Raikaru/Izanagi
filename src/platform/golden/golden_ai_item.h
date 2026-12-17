#ifndef P4_GOLDEN_AI_ITEM_H
#define P4_GOLDEN_AI_ITEM_H
#include "golden_ai.h"
#include "p4pc/game_items.h"
#include "p4pc/golden_domains.h"
#include <stddef.h>
#include <stdint.h>
/* An equipment id as the Golden AI reads it. Below Golden's own 2560 rows the 68-byte row comes from the raw item table (raw points at
 * row 0, size is the table's byte count); above it the row is one a mod added (mod_ids.h): Golden's raw table has none, so the caller
 * passes the mod item registry's row in `added` and the granted skill, a port id there, is translated into Golden's domain.
 * Returns -1 for a row that is not there (id past the raw table without an added row, a skill the map does not carry). */
int p4_golden_ai_item_view(const P4GoldenDomainMap *map,const uint8_t *raw,size_t size,const P4ItemRow *added,
    uint16_t id,P4GoldenAiItem *out);
#endif
