/* Model effect blocks (src/platform/models/p4model_effect.c): chunk lookup in an RMD, the strict EPL validator and
 * the colour/texture/life patcher, all on synthetic bytes (no retail data). */
#include "../src/platform/models/p4model_effect.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* Two spiral emitters in the layout p4model_effect.h describes: 0x90 root, two 0xC0 nodes, two 0x130 sources. */
static size_t epl(uint8_t *b, unsigned texture0, unsigned texture1)
{
    static const uint32_t header[10] = {0xD2, 1, 0, 3, 0x2C, 0xF4, 0, 4, 0x120, 4};
    memset(b, 0, 0x470);
    put32(b + 0x80, 2);
    put32(b + 0x88, 0x90);
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t *node = b + 0x90 + 0xC0 * i, *source = b + 0x210 + 0x130 * i, *params = source + 0x2C;
        put32(node + 0x84, 1);
        put32(node + 0x88, 8);
        put32(node + 0x90, 0x210 + 0x130 * i);
        memcpy(node + 0x9C, "P-SPIRL", 8);
        for (unsigned h = 0; h < 10; ++h) put32(source + 4 * h, header[h]);
        put32(params + 0x24, 1);           /* one particle per frame */
        put32(params + 0xB8, 22);          /* lifetime */
        if (!i) {
            put32(params + 0x30, 0xFF0A50D6u); /* two colour keys on node 0 only */
            put32(params + 0x34, 0xFF0A0E6Eu);
        } else {
            /* node 1: four colour keys (mode 2): start, end, first middle, [0x3C: its fraction, a float], second middle */
            params[0x2C] = 2;
            put32(params + 0x30, 0xFF0032E0u); put32(params + 0x34, 0xFF0A0E14u); put32(params + 0x38, 0xFF0018F6u);
            put32(params + 0x3C, 0x3F000000u); put32(params + 0x40, 0xFF112233u);
            /* and a four-key size curve (mode 2): start, end, first middle, second middle (0x78 and 0x80 are fractions) */
            params[0x60] = 2;
            put32(params + 0x64, 0x3F800000u); put32(params + 0x68, 0x40000000u);
            put32(params + 0x74, 0x40400000u); put32(params + 0x78, 0x3F000000u);
            put32(params + 0x7C, 0x40800000u); put32(params + 0x80, 0x3F400000u);
        }
        put32(source + 0x120, i ? texture1 : texture0);
    }
    return 0x470;
}

/* An RMD-like file: a capacity chunk, then `count` effect chunks (12-byte header, a 20-byte record, skip 2, the EPL). */
static size_t rmd(uint8_t *file, size_t pad, const uint8_t *block, size_t length, unsigned count)
{
    size_t at = pad;
    memset(file, 0, 8192);
    put32(file + at, 0xF0F000F0u); put32(file + at + 4, 2); put32(file + at + 8, 0x40000000u); at += 14;
    for (unsigned i = 0; i < count; ++i) {
        put32(file + at, 0xF0F000E0u); put32(file + at + 4, (uint32_t)length + 20); put32(file + at + 8, 0x40000000u);
        file[at + 12] = (uint8_t)(20 + i); file[at + 14] = (uint8_t)(20 + i);
        put32(file + at + 16, (uint32_t)length); put32(file + at + 20, 2);
        memcpy(file + at + 12 + 20 + 2, block, length);
        at += 12 + 20 + 2 + length;
    }
    put32(file + at, 0x16); put32(file + at + 4, 8); at += 20;
    return at;
}

static int refused(const uint8_t *b, size_t n, const char *needle)
{
    char why[256] = "";
    if (!p4_effect_validate(b, n, why, sizeof why)) return 0;
    return !needle || strstr(why, needle) != NULL;
}

int main(void)
{
    uint8_t block[0x470], copy[0x470], file[8192];
    char why[256];
    const uint8_t *payload;
    uint32_t length, flags;
    uint16_t first, last;
    size_t size = epl(block, 8, 0);
    assert(!p4_effect_validate(block, size, why, sizeof why));
    assert(p4_effect_node_count(block) == 2 && p4_effect_node_colors(block, 0) == 2 && p4_effect_node_colors(block, 1) == 4);

    /* chunk lookup: ordinals count the effect chunks in file order; the payload is inside the file */
    size_t file_size = rmd(file, 0x100, block, size, 2);
    assert(!p4_effect_chunk_find(file, file_size, 0, &payload, &length, &first, &last, &flags));
    assert(length == 0x470 && first == 20 && last == 20 && flags == 0 && !memcmp(payload, block, size));
    assert(!p4_effect_chunk_find(file, file_size, 1, &payload, &length, &first, &last, &flags) && first == 21);
    assert(p4_effect_chunk_find(file, file_size, 2, &payload, &length, &first, &last, &flags));
    /* truncated inside the payload: not found */
    assert(p4_effect_chunk_find(file, 0x100 + 14 + 32 + 0x100, 0, &payload, &length, &first, &last, &flags));
    /* a wrong stamp is not a chunk: the second one becomes ordinal 0 */
    put32(file + 0x100 + 14 + 8, 0);
    assert(!p4_effect_chunk_find(file, file_size, 0, &payload, &length, &first, &last, &flags) && first == 21);

    /* validator refusals */
    memcpy(copy, block, size); put32(copy + 0x80, 0);
    assert(refused(copy, size, "0 nodes"));
    memcpy(copy, block, size); put32(copy + 0x80, 9);
    assert(refused(copy, size, "9 nodes"));
    memcpy(copy, block, size); put32(copy + 0x88, 0x400);                 /* node table out of the effect */
    assert(refused(copy, size, "node table"));
    memcpy(copy, block, size); put32(copy + 0x90 + 0x90, 0x7000);         /* source offset out of range */
    assert(refused(copy, size, "source offset"));
    memcpy(copy, block, size); put32(copy + 0x90 + 0x90, 0x301);          /* misaligned source */
    assert(refused(copy, size, "source offset"));
    memcpy(copy, block, size); put32(copy + 0x210 + 0x1C, 5);             /* another resource kind */
    assert(refused(copy, size, "particle emitters"));
    memcpy(copy, block, size); put32(copy + 0x210 + 0x0C, 4);             /* another emitter id */
    assert(refused(copy, size, "particle emitters"));
    memcpy(copy, block, size); put32(copy + 0x210 + 0x20, 0x500);         /* texture block out of range */
    assert(refused(copy, size, "outside"));
    memcpy(copy, block, size); put32(copy + 0x210 + 0x120, 22);           /* texture index 22 */
    assert(refused(copy, size, "texture index 22"));
    memcpy(copy, block, size); put32(copy + 0x90 + 0x98, 1);              /* a linked child node */
    assert(refused(copy, size, "plain emitter"));
    memcpy(copy, block, size); memset(copy + 0x90 + 0x9C, 'x', 0x24);     /* unterminated name */
    assert(refused(copy, size, "not terminated"));
    memcpy(copy, block, size); put32(copy + 0x210 + 0x2C + 0xB8, 241);    /* lifetime */
    assert(refused(copy, size, "out of range"));
    memcpy(copy, block, size); put32(copy + 0x210 + 0x2C + 0x24, 65);     /* rate */
    assert(refused(copy, size, "out of range"));
    assert(refused(block, 0x470 - 0x120 + 0x10, NULL));                   /* cut short */
    assert(refused(block, P4_EFFECT_BLOCK_MAX + 1, NULL));
    assert(refused(NULL, 0, NULL));

    /* patches: colours replace RGB and keep alpha; texture and life are rewritten; the result still validates */
    memcpy(copy, block, size);
    P4EffectNodePatch patch = {2, {{0xD6, 0x78, 0x0A}, {0x6E, 0x0E, 0x0A}}, 3, 30, -1, -1};
    assert(!p4_effect_patch(copy, size, 0, &patch, why, sizeof why));
    assert(get32(copy + 0x210 + 0x2C + 0x30) == 0xFF0A78D6u && get32(copy + 0x210 + 0x2C + 0x34) == 0xFF0A0E6Eu);
    assert(get32(copy + 0x210 + 0x120) == 3 && get32(copy + 0x210 + 0x2C + 0xB8) == 30);
    assert(!memcmp(copy + 0x340, block + 0x340, 0x130)); /* node 1 untouched */
    patch = (P4EffectNodePatch){3, {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}, -1, -1, -1, -1}; /* more keys than the node has */
    assert(p4_effect_patch(copy, size, 0, &patch, why, sizeof why) && strstr(why, "2 colour keys"));
    /* node 1 has four keys: the fourth is at +0x40, and +0x3C (the first middle's time fraction) is not a colour */
    patch = (P4EffectNodePatch){4, {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, {10, 11, 12}}, -1, -1, -1, -1};
    assert(!p4_effect_patch(copy, size, 1, &patch, why, sizeof why));
    assert(get32(copy + 0x340 + 0x2C + 0x38) == 0xFF090807u && get32(copy + 0x340 + 0x2C + 0x3C) == 0x3F000000u &&
           get32(copy + 0x340 + 0x2C + 0x40) == 0xFF0C0B0Au);
    patch = (P4EffectNodePatch){5, {{1, 2, 3}}, -1, -1, -1, -1};
    assert(p4_effect_patch(copy, size, 1, &patch, why, sizeof why) && strstr(why, "4 colour keys"));
    memcpy(copy, block, size); copy[0x210 + 0x2C + 0x2C] = 3;                              /* colour mode 3 */
    assert(refused(copy, size, "key mode"));
    memcpy(copy, block, size); copy[0x340 + 0x2C + 0x60] = 7;                              /* size mode 7 */
    assert(refused(copy, size, "key mode"));
    memcpy(copy, block, size);
    patch = (P4EffectNodePatch){0, {{0}}, 22, -1, -1, -1};
    assert(p4_effect_patch(copy, size, 0, &patch, why, sizeof why));
    patch = (P4EffectNodePatch){0, {{0}}, -1, 0, -1, -1};
    assert(p4_effect_patch(copy, size, 0, &patch, why, sizeof why));
    patch = (P4EffectNodePatch){0, {{0}}, -1, 241, -1, -1};
    assert(p4_effect_patch(copy, size, 0, &patch, why, sizeof why));
    patch = (P4EffectNodePatch){0, {{0}}, -1, -1, -1, -1};
    assert(p4_effect_patch(copy, size, 2, &patch, why, sizeof why) && strstr(why, "2 nodes"));
    /* size: both particle size keys scale by the percent */
    {
        uint8_t sized[0x470];
        float before, after;
        memcpy(sized, block, size);
        put32(sized + 0x210 + 0x2C + 0x64, 0x3E4E8560u);
        patch = (P4EffectNodePatch){0, {{0}}, -1, -1, 50, -1};
        memcpy(&before, sized + 0x210 + 0x2C + 0x64, 4);
        assert(!p4_effect_patch(sized, size, 0, &patch, why, sizeof why));
        memcpy(&after, sized + 0x210 + 0x2C + 0x64, 4);
        assert(after > before * 0.499f && after < before * 0.501f);
        patch = (P4EffectNodePatch){0, {{0}}, -1, -1, 9, -1};
        assert(p4_effect_patch(sized, size, 0, &patch, why, sizeof why) && strstr(why, "percent"));
        patch = (P4EffectNodePatch){0, {{0}}, -1, -1, 401, -1};
        assert(p4_effect_patch(sized, size, 0, &patch, why, sizeof why));
    }
    /* size also scales the middle keys of the size curve the block's mode uses (and not their time fractions) */
    {
        uint8_t m[0x470];
        float v;
        memcpy(m, block, size);
        patch = (P4EffectNodePatch){0, {{0}}, -1, -1, 50, -1};
        assert(!p4_effect_patch(m, size, 1, &patch, why, sizeof why));
        v = 0.0f; memcpy(&v, m + 0x340 + 0x2C + 0x64, 4); assert(v == 0.5f);
        memcpy(&v, m + 0x340 + 0x2C + 0x68, 4); assert(v == 1.0f);
        memcpy(&v, m + 0x340 + 0x2C + 0x74, 4); assert(v == 1.5f);
        memcpy(&v, m + 0x340 + 0x2C + 0x7C, 4); assert(v == 2.0f);
        assert(get32(m + 0x340 + 0x2C + 0x78) == 0x3F000000u && get32(m + 0x340 + 0x2C + 0x80) == 0x3F400000u);
        /* mode 1: the second middle is unused and stays; mode 0: neither middle is touched */
        memcpy(m, block, size); m[0x340 + 0x2C + 0x60] = 1;
        assert(!p4_effect_patch(m, size, 1, &patch, why, sizeof why));
        memcpy(&v, m + 0x340 + 0x2C + 0x74, 4); assert(v == 1.5f);
        memcpy(&v, m + 0x340 + 0x2C + 0x7C, 4); assert(v == 4.0f);
        memcpy(m, block, size); m[0x340 + 0x2C + 0x60] = 0;
        assert(!p4_effect_patch(m, size, 1, &patch, why, sizeof why));
        memcpy(&v, m + 0x340 + 0x2C + 0x74, 4); assert(v == 3.0f);
    }
    /* rate: particles per frame, 1..8 */
    patch = (P4EffectNodePatch){0, {{0}}, -1, -1, -1, 3};
    memcpy(copy, block, size);
    assert(!p4_effect_patch(copy, size, 1, &patch, why, sizeof why) && get32(copy + 0x340 + 0x2C + 0x24) == 3);
    patch.rate = 0;
    assert(p4_effect_patch(copy, size, 1, &patch, why, sizeof why) && strstr(why, "rate"));
    patch.rate = 9;
    assert(p4_effect_patch(copy, size, 1, &patch, why, sizeof why));
    /* duration: 0 untouched, -1 endless (stored as 0), else frames 1..3600 */
    patch = P4_EFFECT_PATCH_NONE;
    memcpy(copy, block, size);
    assert(!p4_effect_patch(copy, size, 0, &patch, why, sizeof why));
    patch.duration = 90;
    assert(!p4_effect_patch(copy, size, 0, &patch, why, sizeof why) && get32(copy + 0x210 + 0x2C + 0x20) == 90);
    patch.duration = -1;
    assert(!p4_effect_patch(copy, size, 0, &patch, why, sizeof why) && get32(copy + 0x210 + 0x2C + 0x20) == 0);
    patch.duration = 3601;
    assert(p4_effect_patch(copy, size, 0, &patch, why, sizeof why) && strstr(why, "duration"));
    patch.duration = -2;
    assert(p4_effect_patch(copy, size, 0, &patch, why, sizeof why) && strstr(why, "duration"));
    /* placement knobs: local space, offset, axis, blend, alpha and spiral scales */
    {
        uint8_t knobs[0x470];
        memcpy(knobs, block, size);
        P4EffectNodePatch k = P4_EFFECT_PATCH_NONE;
        k.local = 1; k.axis = 2; k.blend = 2; k.alpha = 77;
        k.set = P4_EFFECT_SET_OFFSET | P4_EFFECT_SET_ALPHA | P4_EFFECT_SET_SPEED | P4_EFFECT_SET_HEIGHT | P4_EFFECT_SET_RADIUS;
        k.offset[0] = 1.0f; k.offset[1] = 24.0f; k.offset[2] = -2.5f;
        k.speed = 50; k.height = 100; k.radius = 0;
        float before_speed, after_speed;
        before_speed = 8.0f;
        memcpy(knobs + 0x210 + 0x2C + 0xE4, &before_speed, 4);
        assert(!p4_effect_patch(knobs, size, 0, &k, why, sizeof why));
        memcpy(&after_speed, knobs + 0x210 + 0x2C + 0xE4, 4);
        assert(after_speed == before_speed * 0.5f);
        assert(knobs[0x210 + 0x2C + 0xBC] == 1 && get32(knobs + 0x210 + 0x2C + 0x54) == 2 && get32(knobs + 0x210 + 0x2C + 0x50) == 77);
        float pos[3], rot[4];
        memcpy(pos, knobs + 0x90 + 0x40, 12);
        memcpy(rot, knobs + 0x90 + 0x50, 16);
        assert(pos[0] == 1.0f && pos[1] == 24.0f && pos[2] == -2.5f);
        assert(rot[0] == 1.0f && rot[1] == 0.0f && rot[2] == 0.0f && rot[3] == 0.0f);
        k = P4_EFFECT_PATCH_NONE;
        k.local = 2;
        assert(!p4_effect_patch(knobs, size, 0, &k, why, sizeof why) && knobs[0x210 + 0x2C + 0xBC] == 0);
        k = P4_EFFECT_PATCH_NONE; k.set = P4_EFFECT_SET_OFFSET; k.offset[1] = 201.0f;
        assert(p4_effect_patch(knobs, size, 0, &k, why, sizeof why) && strstr(why, "offset"));
        k = P4_EFFECT_PATCH_NONE; k.set = P4_EFFECT_SET_ALPHA; k.alpha = 256;
        assert(p4_effect_patch(knobs, size, 0, &k, why, sizeof why) && strstr(why, "alpha"));
        k = P4_EFFECT_PATCH_NONE; k.axis = 3;
        assert(p4_effect_patch(knobs, size, 0, &k, why, sizeof why) && strstr(why, "axis"));
        k = P4_EFFECT_PATCH_NONE; k.set = P4_EFFECT_SET_SPEED; k.speed = 401;
        assert(p4_effect_patch(knobs, size, 0, &k, why, sizeof why) && strstr(why, "percents"));
    }
    /* a spark emitter (id 2, a 0xE0-byte block): radius scales its spread (+0xC8) and speed its speed (+0xD0); height is spiral-only */
    {
        uint8_t sp[0x470];
        float v;
        memcpy(sp, block, size);
        put32(sp + 0x210 + 0x0C, 2); put32(sp + 0x210 + 0x14, 0xE0);
        v = 5.0f; memcpy(sp + 0x210 + 0x2C + 0xC8, &v, 4);
        v = 1.0f; memcpy(sp + 0x210 + 0x2C + 0xD0, &v, 4);
        assert(!p4_effect_validate(sp, size, why, sizeof why));
        P4EffectNodePatch k = P4_EFFECT_PATCH_NONE;
        k.set = P4_EFFECT_SET_RADIUS | P4_EFFECT_SET_SPEED; k.radius = 400; k.speed = 250;
        assert(!p4_effect_patch(sp, size, 0, &k, why, sizeof why));
        memcpy(&v, sp + 0x210 + 0x2C + 0xC8, 4); assert(v == 20.0f);
        memcpy(&v, sp + 0x210 + 0x2C + 0xD0, 4); assert(v == 2.5f);
        k = P4_EFFECT_PATCH_NONE; k.set = P4_EFFECT_SET_HEIGHT; k.height = 50;
        assert(p4_effect_patch(sp, size, 0, &k, why, sizeof why) && strstr(why, "spiral emitter only"));
        put32(sp + 0x210 + 0x0C, 1); put32(sp + 0x210 + 0x14, 0xF0);                  /* smoke: neither */
        k = P4_EFFECT_PATCH_NONE; k.set = P4_EFFECT_SET_SPEED; k.speed = 50;
        assert(p4_effect_patch(sp, size, 0, &k, why, sizeof why) && strstr(why, "neither"));
    }
    puts("p4model_effect ok");
    return 0;
}
