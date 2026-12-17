/* Golden mode's play-data checkpoint (include/p4pc/golden_checkpoint.h): the snapshot taken when a dungeon field is ready and restored by BF 4149. */
#include "p4pc/golden_checkpoint.h"
#include "p4pc/game_items.h"
#include "p4pc/game_mode.h"
#include "p4pc/gmem.h"
#include "p4pc/golden_flags.h"
#include "p4pc/table_result.h"
#include "../mods/game_knowledge_runtime_internal.h"
#include <stdio.h>
#include <string.h>

typedef struct CheckpointSection {
    uint32_t tag, address, length;
} CheckpointSection;

/* The save image's sections (datSaveBuildImage 0x0010D7C0): the PS2 engine's definition of its play data. */
static const CheckpointSection all_sections[] = {
#define P4LS_SAVE_SECTION(tag, address, length) { tag, address, length },
#include "p4pc/lockstep_save_sections.inc"
#undef P4LS_SAVE_SECTION
};
enum { SECTION_COUNT = sizeof all_sections / sizeof all_sections[0], MAX_BYTES = 0x10000 };

/* Left out: 0x15, 0x16, 0x17 (field mode, submode and step index, written into the image from the live field state when it is built, not play data); 0x22 (the
 * period byte again, 0x09's address); 0x25, 0x26, 0x27 (the non-compact blocks) and 0x29 (the step table, 63,740 bytes: Golden's whole block is 0xA344). */
static int covered(uint32_t tag)
{
    switch (tag) {
    case 0x15: case 0x16: case 0x17: case 0x22: case 0x25: case 0x26: case 0x27: case 0x29: return 0;
    default: return 1;
    }
}

static struct {
    int valid;
    uint32_t bytes;
    uint8_t data[MAX_BYTES];
    uint8_t extension[P4_FLAGS_SAVE_BYTES];
    int extension_valid;
    P4GameItemsCapture *items;
    P4GameKnowledgeCapture *knowledge;
} checkpoint;

static void sidecars_free(void)
{
    p4_game_tables_items_capture_free(checkpoint.items);
    p4_game_knowledge_capture_free(checkpoint.knowledge);
    checkpoint.items = NULL;
    checkpoint.knowledge = NULL;
}

int p4_golden_checkpoint_wanted(uint32_t major, uint32_t minor)
{
    /* 0x74DA60: field 40..59 in room 0 (the tile dungeon floors) */
    if (((major & 0xFFFFu) - 0x28u) <= 0x13u && (minor & 0xFFFFu) == 0u) return 1;
    /* 0x643BCB..0x643C22: dword compares of the field id */
    if (major == 0x17u) return minor == 1u || minor == 2u || minor == 3u;
    if (major >= 0x18u && major <= 0x1Cu) return minor == 1u || minor == 2u;
    if (major == 0x1Du) return minor == 2u;
    if (major == 0x1Eu || major == 0x1Fu) return minor == 1u || minor == 2u;
    return 0;
}

static uint64_t fnv(uint64_t h, const uint8_t *bytes, uint32_t length)
{
    for (uint32_t i = 0; i < length; ++i) h = (h ^ bytes[i]) * 0x100000001B3ull;
    return h;
}

uint64_t p4_golden_checkpoint_live_digest(void)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (unsigned i = 0; i < SECTION_COUNT; ++i) {
        if (!covered(all_sections[i].tag)) continue;
        h = fnv(h, (const uint8_t *)P4_G2H(all_sections[i].address), all_sections[i].length);
    }
    return h;
}

uint64_t p4_golden_checkpoint_digest(void)
{
    if (!checkpoint.valid) return 0;
    return fnv(0xCBF29CE484222325ull, checkpoint.data, checkpoint.bytes);
}

int p4_golden_checkpoint_valid(void) { return checkpoint.valid; }

int p4_golden_checkpoint_take(void)
{
    checkpoint.valid = 0;
    checkpoint.extension_valid = 0;
    sidecars_free();
    int result = p4_game_tables_items_battle_capture(&checkpoint.items);
    if (result == P4_TABLE_OK) result = p4_game_knowledge_battle_capture(&checkpoint.knowledge);
    if (result != P4_TABLE_OK) {
        sidecars_free();
        fprintf(stderr, "Golden checkpoint: not taken, a native sidecar could not be captured (%s)%c", p4_game_tables_error(result), 10);
        return 1;
    }
    uint32_t at = 0;
    for (unsigned i = 0; i < SECTION_COUNT; ++i) {
        if (!covered(all_sections[i].tag)) continue;
        if (at + all_sections[i].length > MAX_BYTES) {
            sidecars_free();
            fprintf(stderr, "Golden checkpoint: not taken, the play-data sections exceed the buffer%c", 10);
            return 1;
        }
        memcpy(checkpoint.data + at, P4_G2H(all_sections[i].address), all_sections[i].length);
        at += all_sections[i].length;
    }
    checkpoint.bytes = at;
    if (p4_golden_flags_active()) {
        p4_golden_flags_save_payload(checkpoint.extension);
        checkpoint.extension_valid = 1;
    }
    checkpoint.valid = 1;
    return 0;
}

int p4_golden_checkpoint_restore(void)
{
    if (!checkpoint.valid) return 0;
    /* Both sidecars are compared before anything is touched, as the battle retry does: a table that is no longer the captured one refuses the whole restore. */
    if (p4_game_tables_items_battle_matches(checkpoint.items) != P4_TABLE_OK || p4_game_knowledge_battle_matches(checkpoint.knowledge) != P4_TABLE_OK) return -1;
    if (p4_game_tables_items_battle_restore(checkpoint.items) != P4_TABLE_OK) return -1;
    if (p4_game_knowledge_battle_restore(checkpoint.knowledge) != P4_TABLE_OK) return -1;
    uint32_t at = 0;
    for (unsigned i = 0; i < SECTION_COUNT; ++i) {
        if (!covered(all_sections[i].tag)) continue;
        memcpy(P4_G2H(all_sections[i].address), checkpoint.data + at, all_sections[i].length);
        at += all_sections[i].length;
    }
    if (checkpoint.extension_valid) p4_golden_flags_restore_payload(checkpoint.extension, P4_FLAGS_SAVE_BYTES);   /* written by save_payload in take */
    return 1;
}

void p4_golden_checkpoint_field_ready(void)
{
    const uint32_t scene = P4_G32(P4_GPADDR(0x9db0));   /* iGpffff9db0: the field scene state, +0 the field id, +4 the room */
    if (!scene) return;
    p4_golden_checkpoint_floor_ready(P4_G32(scene), P4_G32(scene + 4u));
}

void p4_golden_checkpoint_floor_ready(uint32_t major, uint32_t minor)
{
    if (!p4_golden_checkpoint_wanted(major, minor)) return;
    const int result = p4_golden_checkpoint_take();
    fprintf(stderr, "Golden checkpoint: %s at field %u room %u, play data %016llx%c", result ? "FAILED" : "taken", (unsigned)major, (unsigned)minor,
            (unsigned long long)p4_golden_checkpoint_digest(), 10);
}
