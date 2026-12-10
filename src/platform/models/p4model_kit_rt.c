/* Animation kits at run time (include/p4pc/mod_anim_kit.h, docs/modding/animations.md): what the three mirror hooks do.
 *
 *  apply (mdlAttachWeaponModelSlots, and ready: mdlPrepareModel / mdlCloneModelObject when a model finishes loading, since the
 *    setup callback of a new model runs before its animation table exists): for the model of a party member that has kits,
 *    the weapon in hand decides the set.
 *    - The layer-0 animation table (MdlDispatchAnimTable at model + 0x120: entries[count] of 0x50 bytes, the animation
 *      pointer at +0x40, flag bit 0 of +0x44 = a borrowed pointer the table never destroys) takes the kit's animations
 *      in the slots the kit has. The animations are RtAnimAnimations read from the kit's RtAnim chunks, one set per table;
 *      the retail ones are parked in a record (never destroyed while the table lives: an interpolator may still point
 *      at one) and put back, with the entries that alias them, when the weapon class changes or the table dies. A set
 *      the kit displaces is kept until the table is released too.
 *    - Attach entry 500 (the weapon) moves to the kit's grip node.
 *  row (btlUnitInitFromRecord): the battle party row's hit intervals and motion records are the donor's, so hit frames
 *    land with the borrowed clip's blows; restored when the weapon is not of a kit class.
 *  table_release (mdlDispatchAnimTableRelease): the table's last reference is about to go: retail pointers go back and the
 *    animations the kit built are destroyed here, so the retail destroy never frees one of ours and leaks none.
 * Every path is a no-op unless p4_anim_kits_on. */
#include "p4pc/gmem.h"
#include "p4pc/mod_anim_kit.h"
#include "p4model_retarget.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* retail layouts (decomp/src/Graphics/Model/mdlManager.c) */
#define MODEL_TYPE 0xD4u
#define MODEL_ID 0xD6u
#define MODEL_CLUMP 0xDCu
#define MODEL_LAYER0_TABLE 0x120u   /* layers[0].resource */
#define MODEL_MATRIX_TABLE 0x2C8u
#define TABLE_ENTRIES 0u
#define TABLE_COUNT 8u
#define ENTRY_BYTES 0x50u
#define ENTRY_ANIMATION 0x40u
#define ENTRY_FLAGS 0x44u
#define MATRIX_ENTRY_BYTES 0x50u
#define MATRIX_ENTRY_ID 0x40u
#define MATRIX_ENTRY_FRAME 0x44u
#define WEAPON_ATTACH 500
#define SLOT_MAX P4_RMD_SLOTS_MAX

extern void *p4_model_animation_object(const uint8_t *chunk, size_t size);
extern void p4_model_animation_destroy(void *animation);
extern uint32_t p4_model_clump_node_ids(void *clump, int32_t ids[255]);

typedef struct TableRecord {
    uint32_t table;
    const P4AnimKit *kit;
    uint32_t count;
    uint32_t retail[SLOT_MAX];
    uint32_t owned[SLOT_MAX];
    uint32_t *zombies;
    size_t zombie_count, zombie_capacity;
} TableRecord;

typedef struct GripRecord {
    uint32_t table;
    int32_t frame;
    uint32_t matrix[16];
    int applied;
} GripRecord;

static TableRecord *records;
static size_t record_count, record_capacity;
static GripRecord *grips;
static size_t grip_count, grip_capacity;

static uint8_t *at(uint32_t guest)
{
    return (uint8_t *)P4_G2H(guest);
}

static TableRecord *find_record(uint32_t table)
{
    for (size_t i = 0; i < record_count; ++i)
        if (records[i].table == table) return &records[i];
    return NULL;
}

static uint32_t entry_address(uint32_t table, uint32_t slot)
{
    return P4_G32(table + TABLE_ENTRIES) + slot * ENTRY_BYTES;
}

static void park(TableRecord *r, uint32_t animation)
{
    if (!animation) return;
    if (r->zombie_count == r->zombie_capacity) {
        size_t next = r->zombie_capacity ? r->zombie_capacity * 2 : 8;
        uint32_t *grown = realloc(r->zombies, next * sizeof *grown);
        if (!grown) return; /* a leak of one displaced set, not a crash */
        r->zombies = grown;
        r->zombie_capacity = next;
    }
    r->zombies[r->zombie_count++] = animation;
}

/* Puts the retail pointers back everywhere the kit changed one (its own slots and the entries that alias them). */
static void restore(TableRecord *r)
{
    for (uint32_t s = 0; s < r->count; ++s) {
        const uint32_t entry = entry_address(r->table, s);
        if (P4_G32(entry + ENTRY_ANIMATION) != r->retail[s]) P4_G32(entry + ENTRY_ANIMATION) = r->retail[s];
        if (r->owned[s]) park(r, r->owned[s]);
        r->owned[s] = 0;
    }
    r->kit = NULL;
}

static TableRecord *record_for(uint32_t table)
{
    TableRecord *r = find_record(table);
    if (r) return r;
    const uint32_t count = P4_G16(table + TABLE_COUNT);
    if (!count || count > SLOT_MAX || !P4_G32(table + TABLE_ENTRIES)) return NULL;
    if (record_count == record_capacity) {
        size_t next = record_capacity ? record_capacity * 2 : 8;
        TableRecord *grown = realloc(records, next * sizeof *grown);
        if (!grown) return NULL;
        records = grown;
        record_capacity = next;
    }
    r = &records[record_count++];
    memset(r, 0, sizeof *r);
    r->table = table;
    r->count = count;
    for (uint32_t s = 0; s < count; ++s) r->retail[s] = P4_G32(entry_address(table, s) + ENTRY_ANIMATION);
    return r;
}

static int install(TableRecord *r, const P4AnimKit *kit, const char *model_name)
{
    size_t size = 0;
    const uint8_t *blob = p4_anim_kit_blob(kit, &size);
    const P4KitHeader *h = p4_kit_header(blob);
    unsigned installed = 0, skipped = 0;
    for (uint32_t i = 0; i < h->animations; ++i) {
        const uint32_t slot = p4_kit_animation(blob, i)->slot;
        if (slot >= r->count || !r->retail[slot]) {
            ++skipped;
            continue;
        }
        char error[200] = "";
        const size_t bytes = p4_kit_animation_stream(blob, i, NULL, 0, error, sizeof error);
        uint8_t *chunk = bytes ? malloc(bytes) : NULL;
        void *object = NULL;
        if (chunk) {
            p4_kit_animation_stream(blob, i, chunk, bytes, NULL, 0);
            object = p4_model_animation_object(chunk, bytes);
            free(chunk);
        }
        if (!object) {
            fprintf(stderr, "p4pc: animation kit %s: slot %u of %s could not be built (%s); the slot keeps its own animation\n",
                    p4_anim_kit_name(kit), (unsigned)slot, model_name, error[0] ? error : "RtAnimAnimationStreamRead refused it");
            ++skipped;
            continue;
        }
        const uint32_t guest = P4_H2G(object);
        P4_G32(entry_address(r->table, slot) + ENTRY_ANIMATION) = guest;
        r->owned[slot] = guest;
        for (uint32_t m = 0; m < r->count; ++m) {
            const uint32_t entry = entry_address(r->table, m);
            if (m != slot && (P4_G32(entry + ENTRY_FLAGS) & 1u) && P4_G32(entry + ENTRY_ANIMATION) == r->retail[slot])
                P4_G32(entry + ENTRY_ANIMATION) = guest;
        }
        ++installed;
    }
    r->kit = kit;
    fprintf(stderr, "p4pc: animation kit %s installed on %s: %u slot animations%s\n", p4_anim_kit_name(kit), model_name, installed,
            skipped ? " (the rest keep their own)" : "");
    return 0;
}

static GripRecord *grip_for(uint32_t table)
{
    for (size_t i = 0; i < grip_count; ++i)
        if (grips[i].table == table) return &grips[i];
    if (grip_count == grip_capacity) {
        size_t next = grip_capacity ? grip_capacity * 2 : 8;
        GripRecord *grown = realloc(grips, next * sizeof *grown);
        if (!grown) return NULL;
        grips = grown;
        grip_capacity = next;
    }
    GripRecord *g = &grips[grip_count++];
    memset(g, 0, sizeof *g);
    g->table = table;
    return g;
}

/* Attach entry 500 of the model's matrix table: the kit's grip node and matrix, or the retail ones back. */
static void apply_grip(uint32_t model, const P4AnimKit *kit)
{
    const uint32_t table = P4_G32(model + MODEL_MATRIX_TABLE);
    if (!table) return;
    const uint32_t count = P4_G16(table), entries = P4_G32(table + 4);
    uint32_t entry = 0;
    for (uint32_t i = 0; i < count && !entry; ++i)
        if ((int32_t)P4_G32(entries + i * MATRIX_ENTRY_BYTES + MATRIX_ENTRY_ID) == WEAPON_ATTACH) entry = entries + i * MATRIX_ENTRY_BYTES;
    if (!entry) return;
    GripRecord *g = grip_for(table);
    if (!g) return;
    if (!kit || p4_kit_header(p4_anim_kit_blob(kit, NULL))->gripMode == P4_KIT_GRIP_NONE) {
        if (g->applied) {
            for (int w = 0; w < 16; ++w) P4_G32(entry + 4u * w) = g->matrix[w];
            P4_G32(entry + MATRIX_ENTRY_FRAME) = (uint32_t)g->frame;
            g->applied = 0;
        }
        return;
    }
    const P4KitHeader *h = p4_kit_header(p4_anim_kit_blob(kit, NULL));
    if (!g->applied) {
        for (int w = 0; w < 16; ++w) g->matrix[w] = P4_G32(entry + 4u * w);
        g->frame = (int32_t)P4_G32(entry + MATRIX_ENTRY_FRAME);
        g->applied = 1;
    }
    /* right, up, at, pos; the flag and pad words stay the retail entry's */
    static const float identity[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    const float *m = h->gripMode == P4_KIT_GRIP_DRIVEN ? identity : h->gripMatrix;
    for (int row = 0; row < 4; ++row)
        for (int c = 0; c < 3; ++c) {
            uint32_t bits;
            memcpy(&bits, &m[row * 3 + c], 4);
            P4_G32(entry + 4u * (row * 4 + c)) = bits;
        }
    P4_G32(entry + MATRIX_ENTRY_FRAME) = (uint32_t)h->gripNode;
}

void p4_anim_kit_apply(uint32_t model, uint32_t item)
{
    if (!p4_anim_kits_on) return;
    if (P4_G16(model + MODEL_TYPE) != 1) return;
    const uint32_t unit = P4_G16(model + MODEL_ID);
    if (!p4_anim_kits_unit(unit)) return;
    const P4AnimKit *kit = p4_anim_kit_for(unit, item & 0xFFFFu);
    char name[32];
    snprintf(name, sizeof name, "unit %u", (unsigned)unit);
    const uint32_t table = P4_G32(model + MODEL_LAYER0_TABLE);
    if (!table) {
        fprintf(stderr, "p4pc: animation kit: the model of %s has no animation table yet; item %u keeps the retail set\n", name, (unsigned)item);
        return;
    }
    TableRecord *r = record_for(table);
    if (!r) return;
    if (kit) {
        const uint8_t *blob = p4_anim_kit_blob(kit, NULL);
        const P4KitHeader *h = p4_kit_header(blob);
        /* the kit is built for one hierarchy: refuse a model whose hierarchy differs (a clump not read yet is the one the
         * kit was cooked from: every costume of the party member has the same nodes) */
        int32_t ids[255];
        const uint32_t nodes = p4_model_clump_node_ids(at(P4_G32(model + MODEL_CLUMP)), ids);
        if (nodes && (nodes != h->nodes || memcmp(ids, p4_kit_node_ids(blob), nodes * sizeof ids[0]))) {
            fprintf(stderr, "p4pc: animation kit %s: the hierarchy of %s differs from the one it was cooked for; the retail set stays\n",
                    p4_anim_kit_name(kit), name);
            kit = NULL;
        }
    }
    if (r->kit != kit) {
        if (r->kit) restore(r);
        if (kit) install(r, kit, name);
    }
    apply_grip(model, r->kit);
}

void p4_anim_kit_ready(uint32_t model)
{
    extern int32_t datGetEquippedItemByUnit(int16_t unitId, int16_t slotIndex);
    if (!p4_anim_kits_on || P4_G16(model + MODEL_TYPE) != 1) return;
    const uint32_t unit = P4_G16(model + MODEL_ID);
    if (!p4_anim_kits_unit(unit)) return;
    p4_anim_kit_apply(model, (uint32_t)datGetEquippedItemByUnit((int16_t)unit, 0));
}

/* retail layouts: the loaded-model registry (D_00922BE0: one list head per model type, Model.next at +0x308) and the model flags */
#define MODEL_FLAGS 0xD8u
#define MODEL_NEXT 0x308u
#define MODEL_REGISTRY 0x00922BE0u
#define MODEL_FLAG_READY 0x1000u
#define MODEL_TYPE_PARTY 1u
#define MODEL_WEAPON_SLOTS 5u
extern void mdlDetachSlotModel(uint8_t *model, uint16_t slot);
extern void mdlRunSetupCallback(void *model);

void p4_anim_kit_equipment_changed(uint32_t unit)
{
    if (!p4_anim_kits_on || !p4_anim_kits_unit(unit)) return;
    uint32_t guard = 0;
    for (uint32_t m = P4_G32(MODEL_REGISTRY + 4u * MODEL_TYPE_PARTY); m && guard < 64; m = P4_G32(m + MODEL_NEXT), ++guard) {
        if (P4_G16(m + MODEL_TYPE) != MODEL_TYPE_PARTY || P4_G16(m + MODEL_ID) != unit || !(P4_G32(m + MODEL_FLAGS) & MODEL_FLAG_READY)) continue;
        for (uint32_t layer = 0; layer < MODEL_WEAPON_SLOTS; ++layer) mdlDetachSlotModel(at(m), (uint16_t)layer);
        mdlRunSetupCallback(at(m));
    }
}

typedef struct RowState {
    uint8_t retail[P4_KIT_ROW_BYTES], written[P4_KIT_ROW_BYTES];
    uint16_t retailKind, writtenKind;
    int valid;
} RowState;
static RowState row_state[16];

uint32_t p4_anim_kit_gameplay_kind(uint32_t unit, uint32_t kind)
{
    if (!p4_anim_kits_on || unit >= 16 || !row_state[unit].valid || kind != row_state[unit].writtenKind) return kind;
    return row_state[unit].retailKind;
}

void p4_anim_kit_row(uint32_t unit, uint32_t row)
{
    extern int32_t datGetEquippedItemByUnit(int16_t unitId, int16_t slotIndex);
    if (!p4_anim_kits_on || unit >= 16 || !row || !p4_anim_kits_unit(unit)) return;
    RowState *s = &row_state[unit];
    uint8_t *cur = at(row) + P4_KIT_ROW_FIRST;
    uint8_t *kind = at(row) + 0x14A; /* the party-table kind byte: which hit effect and sound slots the Attack skill takes */
    const uint16_t kindNow = (uint16_t)(kind[0] | kind[1] << 8);
    if (!s->valid || memcmp(cur, s->written, sizeof s->written) || kindNow != s->writtenKind) { /* a row not written by us: the retail one */
        memcpy(s->retail, cur, sizeof s->retail);
        s->retailKind = kindNow;
        s->valid = 1;
    }
    const P4AnimKit *kit = p4_anim_kit_for(unit, (uint32_t)datGetEquippedItemByUnit((int16_t)unit, 0) & 0xFFFFu);
    const P4KitHeader *h = kit ? p4_kit_header(p4_anim_kit_blob(kit, NULL)) : NULL;
    const uint8_t *want = h && h->hasRow ? h->row : s->retail;
    memcpy(cur, want, sizeof s->written);
    memcpy(s->written, want, sizeof s->written);
    s->writtenKind = h && h->hasKind ? (uint16_t)h->kind : s->retailKind;
    kind[0] = (uint8_t)s->writtenKind;
    kind[1] = (uint8_t)(s->writtenKind >> 8);
}

void p4_anim_kit_table_release(uint32_t table)
{
    if (!p4_anim_kits_on) return;
    for (size_t i = 0; i < record_count; ++i) {
        TableRecord *r = &records[i];
        if (r->table != table) continue;
        uint32_t owned[SLOT_MAX];
        memcpy(owned, r->owned, sizeof owned);
        restore(r); /* parks the owned set with the displaced ones */
        for (size_t z = 0; z < r->zombie_count; ++z) p4_model_animation_destroy(at(r->zombies[z]));
        free(r->zombies);
        *r = records[--record_count];
        return;
    }
}

void p4_anim_kits_table_clear(void);

void p4_anim_kits_session_end(void)
{
    /* no table outlives the session: the game destroyed every model first */
    for (size_t i = 0; i < record_count; ++i) free(records[i].zombies);
    free(records);
    records = NULL;
    record_count = record_capacity = 0;
    free(grips);
    grips = NULL;
    grip_count = grip_capacity = 0;
    p4_anim_kits_table_clear();
}
