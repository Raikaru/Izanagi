/* Golden mode's play-data checkpoint (src/platform/golden/golden_checkpoint.c): the field guard of 0x643BC1..0x643C22 for every field id and room, the copy
 * of the covered save-image sections plus the flag extension and both sidecars, the restore, and what is left alone. Guest memory at the retail addresses,
 * fake sidecars with the real call contract (the same as battle_defeat_test.c). */
#include "guest_test.h"
#include "p4pc/game_items.h"
#include "p4pc/game_mode.h"
#include "p4pc/golden_checkpoint.h"
#include "p4pc/golden_flags.h"
#include "p4pc/table_result.h"
#include "../src/platform/mods/game_knowledge_runtime_internal.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "golden_checkpoint: FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static int failures;
static P4GameMode game_mode = P4_GAME_MODE_GOLDEN;
P4GameMode p4_game_mode(void) { return game_mode; }

typedef struct FakeSidecar { int active, fail_capture; unsigned generation, restores, frees; uint32_t data[4]; } FakeSidecar;
static FakeSidecar fake_items, fake_knowledge;
struct P4GameItemsCapture { uint32_t data[4]; unsigned generation; };
struct P4GameKnowledgeCapture { uint32_t data[4]; unsigned generation; };
const char *p4_game_tables_error(int result) { return result == P4_TABLE_NOMEM ? "out of memory" : "error"; }
static int fake_capture(FakeSidecar *side, void **out)
{
    *out = NULL;
    if (!side->active) return P4_TABLE_OK;
    if (side->fail_capture) return P4_TABLE_NOMEM;
    struct P4GameItemsCapture *capture = calloc(1, sizeof *capture);
    memcpy(capture->data, side->data, sizeof capture->data);
    capture->generation = side->generation;
    *out = capture;
    return P4_TABLE_OK;
}
static int fake_matches(const FakeSidecar *side, const struct P4GameItemsCapture *capture)
{
    if (!side->active) return capture ? P4_TABLE_CONFLICT : P4_TABLE_OK;
    return capture && capture->generation == side->generation ? P4_TABLE_OK : P4_TABLE_CONFLICT;
}
static int fake_restore(FakeSidecar *side, const struct P4GameItemsCapture *capture)
{
    int result = fake_matches(side, capture);
    if (result || !side->active) return result;
    memcpy(side->data, capture->data, sizeof side->data);
    ++side->restores;
    return P4_TABLE_OK;
}
int p4_game_tables_items_battle_capture(struct P4GameItemsCapture **out) { return fake_capture(&fake_items, (void **)out); }
int p4_game_tables_items_battle_matches(const struct P4GameItemsCapture *c) { return fake_matches(&fake_items, c); }
int p4_game_tables_items_battle_restore(const struct P4GameItemsCapture *c) { return fake_restore(&fake_items, c); }
void p4_game_tables_items_capture_free(struct P4GameItemsCapture *c) { if (c) ++fake_items.frees; free(c); }
int p4_game_knowledge_battle_capture(struct P4GameKnowledgeCapture **out) { return fake_capture(&fake_knowledge, (void **)out); }
int p4_game_knowledge_battle_matches(const struct P4GameKnowledgeCapture *c) { return fake_matches(&fake_knowledge, (const struct P4GameItemsCapture *)c); }
int p4_game_knowledge_battle_restore(const struct P4GameKnowledgeCapture *c) { return fake_restore(&fake_knowledge, (const struct P4GameItemsCapture *)c); }
void p4_game_knowledge_capture_free(struct P4GameKnowledgeCapture *c) { if (c) ++fake_knowledge.frees; free(c); }

#define GUEST_BASE 0x00796000u
#define GUEST_SIZE 0x6000u
static uint8_t *at(uint32_t address) { return (uint8_t *)P4_G2H(address); }
static void fill(uint8_t seed) { for (uint32_t i = 0; i < GUEST_SIZE; ++i) at(GUEST_BASE)[i] = (uint8_t)(seed + i * 7u); }
/* a covered section compared with the bytes it had when the checkpoint was taken */
static int same(const uint8_t *kept, uint32_t address, uint32_t length) { return memcmp(at(address), kept + (address - GUEST_BASE), length) == 0; }

int main(void)
{
    if (p4t_guest_map(GUEST_BASE, GUEST_SIZE) || p4t_guest_map(0x00762000u, 0x1000u)) return 77;
    /* the guard: band A (field 40..59, room 0) and the dungeon lobby / boss-room fields, nothing else */
    for (uint32_t major = 0; major < 0x60u; ++major) {
        for (uint32_t minor = 0; minor < 6u; ++minor) {
            int expect = 0;
            if (major >= 0x28u && major <= 0x3Bu && minor == 0u) expect = 1;
            if (major == 0x17u && minor >= 1u && minor <= 3u) expect = 1;
            if (((major >= 0x18u && major <= 0x1Cu) || major == 0x1Eu || major == 0x1Fu) && (minor == 1u || minor == 2u)) expect = 1;
            if (major == 0x1Du && minor == 2u) expect = 1;
            CHECK(p4_golden_checkpoint_wanted(major, minor) == expect);
        }
    }
    CHECK(p4_golden_checkpoint_wanted(0x10000u + 0x2Cu, 0u) == 1);   /* the band A test is a 16-bit compare, like the exe's movzx */
    CHECK(p4_golden_checkpoint_wanted(0x2Cu, 0x10000u) == 1);

    /* no checkpoint: the restore touches nothing and says so */
    fill(1);
    uint64_t before = p4_golden_checkpoint_live_digest();
    CHECK(!p4_golden_checkpoint_valid() && p4_golden_checkpoint_digest() == 0 && p4_golden_checkpoint_restore() == 0 && p4_golden_checkpoint_live_digest() == before);
    /* a field outside the guard takes nothing */
    p4_golden_checkpoint_floor_ready(7u, 2u);
    CHECK(!p4_golden_checkpoint_valid());
    /* the root's hook reads the field scene state (iGpffff9db0 = gp - 0x6250: a pointer to the id words, +0 field, +4 room) */
    {
        const uint32_t scene_pointer = 0x00762EA0u, scene = 0x00762F00u;
        CHECK(P4_GPADDR(0x9db0) == scene_pointer);
        memset(at(scene), 0, 8);
        memset(at(scene_pointer), 0, 4);
        p4_golden_checkpoint_field_ready();                                    /* no scene state yet */
        CHECK(!p4_golden_checkpoint_valid());
        memcpy(at(scene_pointer), &scene, 4);
        *(uint32_t *)at(scene) = 7u; *(uint32_t *)at(scene + 4u) = 2u;           /* the home: no checkpoint */
        p4_golden_checkpoint_field_ready();
        CHECK(!p4_golden_checkpoint_valid());
        *(uint32_t *)at(scene) = 0x1Eu; *(uint32_t *)at(scene + 4u) = 3u;        /* field 30 room 3: not in the guard */
        p4_golden_checkpoint_field_ready();
        CHECK(!p4_golden_checkpoint_valid());
        *(uint32_t *)at(scene) = 0x1Eu; *(uint32_t *)at(scene + 4u) = 2u;        /* field 30 room 2: a boss-room field */
        p4_golden_checkpoint_field_ready();
        CHECK(p4_golden_checkpoint_valid());
        fake_items.active = fake_knowledge.active = 0;
        memset(at(scene_pointer), 0, 4);
    }

    /* take, change everything, restore */
    fill(11);
    uint32_t *flags = (uint32_t *)at(0x0079B1CCu);
    uint32_t *values = (uint32_t *)at(0x0079B48Cu);
    memset(flags, 0, 704);
    p4_golden_flag_set(flags, 0x1650, 1);                 /* the extension, past the retail array */
    p4_golden_value_set(values, 0xC0, 1234u);
    fake_items.active = fake_knowledge.active = 1; fake_items.data[0] = 5; fake_knowledge.data[0] = 9;
    p4_golden_checkpoint_floor_ready(0x2Cu, 0u);
    CHECK(p4_golden_checkpoint_valid());
    const uint64_t taken = p4_golden_checkpoint_digest();
    const uint64_t live_at_take = p4_golden_checkpoint_live_digest();
    CHECK(taken != 0 && live_at_take != 0);
    static uint8_t kept[GUEST_SIZE];
    memcpy(kept, at(GUEST_BASE), GUEST_SIZE);
    /* the party records, items, personas, flags, money, the extension and both sidecars all change */
    memset(at(0x00796E50u), 0xEE, 0x88u * 10u);
    memset(at(0x0079757Au), 0x33, 1536);
    memset(at(0x0079B1CCu), 0x77, 704);
    memset(at(0x0079B68Cu), 0x44, 4);
    memset(at(0x007981CCu), 0x55, 12288);
    p4_golden_flag_set(flags, 0x1650, 0);
    p4_golden_flag_set(flags, 0x1700, 1);
    p4_golden_value_set(values, 0xC0, 99u);
    /* what the checkpoint does not cover: field mode / submode / step index (0x79B698..0x79B6A3) and the bytes past the last section */
    memset(at(0x0079B698u), 0x66, 12);
    memset(at(0x0079BEF8u + 4u), 0x99, 0x80);
    uint8_t outside[12];
    uint8_t beyond[0x80];
    memcpy(outside, at(0x0079B698u), 12);
    memcpy(beyond, at(0x0079BEF8u + 4u), 0x80);
    fake_items.data[0] = 6; fake_knowledge.data[0] = 10;
    CHECK(p4_golden_checkpoint_live_digest() != live_at_take);
    CHECK(p4_golden_checkpoint_restore() == 1);
    CHECK(p4_golden_checkpoint_live_digest() == live_at_take);
    CHECK(fake_items.data[0] == 5 && fake_knowledge.data[0] == 9 && fake_items.restores == 1 && fake_knowledge.restores == 1);
    CHECK(p4_golden_flag_get(flags, 0x1650) == 1 && p4_golden_flag_get(flags, 0x1700) == 0 && p4_golden_value_get(values, 0xC0) == 1234u);
    CHECK(memcmp(at(0x0079B698u), outside, 12) == 0 && memcmp(at(0x0079BEF8u + 4u), beyond, 0x80) == 0);
    /* the digest above covers every section; these name the ones that matter to a player when one fails */
    CHECK(same(kept, 0x0079757Au, 1536));     /* item counts */
    CHECK(same(kept, 0x007981CCu, 12288));    /* Persona stock */
    CHECK(same(kept, 0x0079B68Cu, 4));        /* money */
    CHECK(same(kept, 0x007973C4u, 72));       /* the protagonist's record: HP, SP */
    CHECK(same(kept, 0x00796E54u, 72));       /* party slot 0's record */
    CHECK(same(kept, 0x00796EDCu, 72));       /* party slot 1's record */
    /* a restore is repeatable: the checkpoint stays until the next one is taken */
    memset(at(0x0079757Au), 0, 1536);
    CHECK(p4_golden_checkpoint_restore() == 1 && p4_golden_checkpoint_live_digest() == live_at_take);

    /* a new checkpoint replaces the old one */
    memset(at(0x0079757Au), 0x21, 1536);
    p4_golden_checkpoint_floor_ready(0x17u, 3u);
    CHECK(p4_golden_checkpoint_digest() != taken);
    memset(at(0x0079757Au), 0, 1536);
    CHECK(p4_golden_checkpoint_restore() == 1 && at(0x0079757Au)[0] == 0x21 && at(0x0079757Au)[1535] == 0x21);

    /* a sidecar that is no longer the captured one refuses the whole restore, touching nothing */
    fill(77);
    const uint64_t changed = p4_golden_checkpoint_live_digest();
    ++fake_items.generation;
    CHECK(p4_golden_checkpoint_restore() == -1 && p4_golden_checkpoint_live_digest() == changed);
    --fake_items.generation;
    fake_knowledge.active = 0;
    CHECK(p4_golden_checkpoint_restore() == -1 && p4_golden_checkpoint_live_digest() == changed);
    fake_knowledge.active = 1;
    CHECK(p4_golden_checkpoint_restore() == 1 && at(0x0079757Au)[0] == 0x21);

    /* a sidecar that cannot be captured drops the previous checkpoint rather than keep a half-built one */
    fake_items.fail_capture = 1;
    CHECK(p4_golden_checkpoint_take() != 0 && !p4_golden_checkpoint_valid() && p4_golden_checkpoint_restore() == 0);
    fake_items.fail_capture = 0;
    CHECK(p4_golden_checkpoint_take() == 0 && p4_golden_checkpoint_valid());

    /* no sidecar active (nothing to restore): the guest part still works, and every capture is freed */
    fake_items.active = fake_knowledge.active = 0;
    CHECK(p4_golden_checkpoint_take() == 0);
    fill(99);
    CHECK(p4_golden_checkpoint_restore() == 1);
    CHECK(fake_items.frees > 0 && fake_knowledge.frees > 0);

    if (failures) return 1;
    puts("golden_checkpoint: ok");
    return 0;
}
