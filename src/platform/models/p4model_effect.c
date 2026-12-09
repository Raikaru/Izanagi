/* Model effect blocks (RMD chunk 0xF0F000E0): find, validate and patch. See p4model_effect.h. */
#include "p4model_effect.h"

#include <stdio.h>
#include <string.h>

#define CHUNK_HEADER 12u
#define CHUNK_RECORD 20u
#define ROOT_NODE_COUNT 0x80u
#define ROOT_NODE_TABLE 0x88u
#define ROOT_FIRST_NODE 0x90u
#define NODE_BYTES 0xC0u
#define NODE_SOURCE 0x90u
#define NODE_SOURCE_INDEX 0x94u
#define NODE_SOURCE_FLAGS 0x98u
#define NODE_NAME 0x9Cu
#define NODE_NAME_BYTES 0x24u
/* The source descriptor of a particle emitter, offsets from its start. */
#define SRC_TYPE 0x00u        /* 0xD2 */
#define SRC_FAMILY 0x04u      /* 1: a particle emitter (rings 12 and sprites 10 are not supported) */
#define SRC_ID 0x0Cu          /* 1 smoke, 2 spark, 3 spiral, 5 hit spark */
#define SRC_PARAMS 0x10u      /* offset of the parameter block */
#define SRC_PARAMS_SIZE 0x14u
#define SRC_KIND 0x1Cu        /* 4: texture by index */
#define SRC_RESOURCE 0x20u
#define SRC_RESOURCE_SIZE 0x24u
#define SRC_BYTES 0x28u
#define PARAMS_DURATION 0x20u /* WaveSpawnParameters.emissionDuration */
#define PARAMS_RATE 0x24u
#define PARAMS_COLOR_MODE 0x2Cu /* u8: 0 = two colour keys (start, end), 1 = three (+ a middle), 2 = four (+ a second middle) */
/* The colour keys, in order: start, end, first middle, second middle. 0x3C and 0x44 are the middles' time fractions (floats). */
static const unsigned COLOR_OFFSETS[4] = {0x30u, 0x34u, 0x38u, 0x40u};
#define PARAMS_SIZE_MODE 0x60u /* u8: 0 = start -> end, 1 = start -> first middle -> end, 2 = start -> first -> second -> end */
#define PARAMS_SIZE_START 0x64u /* sprite size keys; 0x58 and 0x5C are the fade-in and fade-out fractions, 0x78 and 0x80 the middles' fractions */
#define PARAMS_SIZE_END 0x68u
#define PARAMS_SIZE_FIRST 0x74u
#define PARAMS_SIZE_SECOND 0x7Cu
#define PARAMS_LIFETIME 0xB8u
#define PARAMS_ALPHA 0x50u
#define PARAMS_BLEND 0x54u
#define PARAMS_LOCAL 0xBCu    /* one byte: 1 = emitter space is the attach point's frame */
#define SPIRAL_HEIGHT 0xC8u
#define SPIRAL_RADIUS 0xCCu
#define SPIRAL_END_RADIUS 0xD4u
#define SPIRAL_SPEED 0xE4u
#define SPARK_SPREAD 0xC8u    /* P-SPARK: the radius the sparks start in (MdlEffectMotionParameters.spread) */
#define SPARK_SPEED 0xD0u
#define NODE_POSITION 0x40u   /* three floats */
#define NODE_ROTATION 0x50u   /* a quaternion x, y, z, w */

static uint32_t u32at(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static float f32at(const uint8_t *p) { uint32_t b = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; float f; memcpy(&f, &b, sizeof f); return f; }
static void putf(uint8_t *p, float f) { uint32_t b; memcpy(&b, &f, sizeof b); p[0] = (uint8_t)b; p[1] = (uint8_t)(b >> 8); p[2] = (uint8_t)(b >> 16); p[3] = (uint8_t)(b >> 24); }
static uint32_t u16at(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static int refuse(char *why, size_t capacity, const char *format, unsigned a, unsigned b)
{
    if (why && capacity) snprintf(why, capacity, format, a, b);
    return -1;
}

int p4_effect_chunk_find(const uint8_t *file, size_t size, unsigned ordinal, const uint8_t **payload, uint32_t *length,
                         uint16_t *first, uint16_t *last, uint32_t *flags)
{
    unsigned seen = 0;
    if (!file || size < CHUNK_HEADER + CHUNK_RECORD) return -1;
    for (size_t at = 0; at + CHUNK_HEADER + CHUNK_RECORD <= size; ++at) {
        /* 0xF0F000E0 little endian, then the chunk's length and the Atlus stamp 0x40000000. */
        if (file[at] != 0xE0 || file[at + 1] != 0x00 || file[at + 2] != 0xF0 || file[at + 3] != 0xF0) continue;
        if (u32at(file + at + 8) != 0x40000000u) continue;
        const uint8_t *record = file + at + CHUNK_HEADER;
        const uint32_t epl = u32at(record + 4), skip = u32at(record + 8);
        if (epl < ROOT_FIRST_NODE || epl > P4_EFFECT_BLOCK_MAX || skip > 64u) continue;
        const size_t start = at + CHUNK_HEADER + CHUNK_RECORD + skip;
        if (start > size || epl > size - start) continue;
        if (seen++ != ordinal) continue;
        if (payload) *payload = file + start;
        if (length) *length = epl;
        if (first) *first = (uint16_t)u16at(record);
        if (last) *last = (uint16_t)u16at(record + 2);
        if (flags) *flags = u32at(record + 12);
        return 0;
    }
    return -1;
}

static int node_source(const uint8_t *epl, size_t size, unsigned node, size_t *source, char *why, size_t capacity)
{
    const uint32_t table = u32at(epl + ROOT_NODE_TABLE), count = u32at(epl + ROOT_NODE_COUNT);
    if (node >= count) return refuse(why, capacity, "node %u: the effect has %u nodes", node, count);
    const uint8_t *n = epl + table + (size_t)node * NODE_BYTES;
    const uint32_t offset = u32at(n + NODE_SOURCE);
    if (offset < ROOT_FIRST_NODE || offset > size || size - offset < SRC_BYTES) return refuse(why, capacity, "node %u: source offset %u is outside the effect", node, offset);
    *source = offset;
    return 0;
}

int p4_effect_validate(const uint8_t *epl, size_t size, char *why, size_t capacity)
{
    if (!epl || size < ROOT_FIRST_NODE + NODE_BYTES || size > P4_EFFECT_BLOCK_MAX)
        return refuse(why, capacity, "the effect must be %u to %u bytes", ROOT_FIRST_NODE + NODE_BYTES, P4_EFFECT_BLOCK_MAX);
    const uint32_t count = u32at(epl + ROOT_NODE_COUNT), table = u32at(epl + ROOT_NODE_TABLE);
    if (count < 1 || count > P4_EFFECT_NODES_MAX) return refuse(why, capacity, "the effect has %u nodes; 1 to %u are allowed", count, P4_EFFECT_NODES_MAX);
    if (table < ROOT_FIRST_NODE || (table & 3u) || table > size || (size - table) / NODE_BYTES < count)
        return refuse(why, capacity, "the node table at %u (%u nodes) is outside the effect", table, count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *n = epl + table + (size_t)i * NODE_BYTES;
        if (u32at(n + NODE_SOURCE_FLAGS) != 0 || u32at(n + NODE_SOURCE_INDEX) != 0)
            return refuse(why, capacity, "node %u: only plain emitter nodes are supported (flags %u)", i, u32at(n + NODE_SOURCE_FLAGS));
        unsigned terminated = 0;
        for (unsigned c = 0; c < NODE_NAME_BYTES; ++c) if (!n[NODE_NAME + c]) { terminated = 1; break; }
        if (!terminated) return refuse(why, capacity, "node %u: the name is not terminated", i, 0);
        const uint32_t source = u32at(n + NODE_SOURCE);
        if (source < ROOT_FIRST_NODE || (source & 3u) || source > size || size - source < SRC_BYTES)
            return refuse(why, capacity, "node %u: source offset %u is outside the effect", i, source);
        const uint8_t *s = epl + source;
        const uint32_t id = u32at(s + SRC_ID), params_bytes = u32at(s + SRC_PARAMS_SIZE);
        const uint32_t expected = id == 1u ? 0xF0u : id == 2u ? 0xE0u : id == 3u ? 0xF4u : id == 5u ? 0xE8u : 0u;
        if (u32at(s + SRC_TYPE) != 0xD2u || u32at(s + SRC_FAMILY) != 1u || !expected || u32at(s + SRC_KIND) != 4u ||
            u32at(s + SRC_PARAMS) != 0x2Cu || params_bytes != expected || u32at(s + SRC_RESOURCE_SIZE) != 4u)
            return refuse(why, capacity, "node %u: only particle emitters (smoke, spark, spiral, hit spark; kind 4) are supported", i, 0);
        const uint32_t resource = u32at(s + SRC_RESOURCE);
        if (source > size || size - source < 0x2Cu + params_bytes || resource < 0x2Cu + params_bytes || resource > size - source || size - source - resource < 4u)
            return refuse(why, capacity, "node %u: the emitter's parameter or texture block is outside the effect", i, 0);
        if (s[0x2Cu + PARAMS_COLOR_MODE] > 2u || s[0x2Cu + PARAMS_SIZE_MODE] > 2u)
            return refuse(why, capacity, "node %u: the colour or size key mode is not 0, 1 or 2", i, 0);
        if (u32at(s + resource) >= P4_EFFECT_TEXTURES)
            return refuse(why, capacity, "node %u: texture index %u is out of range", i, u32at(s + resource));
        const uint8_t *p = s + 0x2Cu;
        const uint32_t duration = u32at(p + PARAMS_DURATION), rate = u32at(p + PARAMS_RATE), life = u32at(p + PARAMS_LIFETIME);
        if (duration > 3600u || rate > 64u || life > P4_EFFECT_LIFE_MAX)
            return refuse(why, capacity, "node %u: emission duration, rate or lifetime is out of range (%u)", i, life);
    }
    return 0;
}

unsigned p4_effect_node_count(const uint8_t *epl)
{
    return epl ? u32at(epl + ROOT_NODE_COUNT) : 0;
}

unsigned p4_effect_node_colors(const uint8_t *epl, unsigned node)
{
    const uint32_t table = u32at(epl + ROOT_NODE_TABLE);
    const uint32_t source = u32at(epl + table + (size_t)node * NODE_BYTES + NODE_SOURCE);
    const unsigned mode = epl[source + 0x2Cu + PARAMS_COLOR_MODE];
    return mode > 2u ? 0u : mode + 2u;
}

int p4_effect_patch(uint8_t *epl, size_t size, unsigned node, const P4EffectNodePatch *patch, char *why, size_t capacity)
{
    size_t source;
    if (p4_effect_validate(epl, size, why, capacity)) return -1;
    if (node_source(epl, size, node, &source, why, capacity)) return -1;
    uint8_t *params = epl + source + 0x2Cu;
    if (patch->colorCount) {
        const unsigned have = p4_effect_node_colors(epl, node);
        if (patch->colorCount > have)
            return refuse(why, capacity, "colors: the node has %u colour keys, %u given", have, patch->colorCount);
        for (unsigned i = 0; i < patch->colorCount; ++i) {
            uint8_t *key = params + COLOR_OFFSETS[i];
            key[0] = patch->colors[i][0];
            key[1] = patch->colors[i][1];
            key[2] = patch->colors[i][2];
        }
    }
    if (patch->texture >= 0) {
        if ((unsigned)patch->texture >= P4_EFFECT_TEXTURES)
            return refuse(why, capacity, "texture: %u is not below %u", (unsigned)patch->texture, P4_EFFECT_TEXTURES);
        put32(epl + source + u32at(epl + source + SRC_RESOURCE), (uint32_t)patch->texture);
    }
    if (patch->life >= 0) {
        if (patch->life < 1 || (unsigned)patch->life > P4_EFFECT_LIFE_MAX)
            return refuse(why, capacity, "life: %u is not 1 to %u", (unsigned)patch->life, P4_EFFECT_LIFE_MAX);
        put32(params + PARAMS_LIFETIME, (uint32_t)patch->life);
    }
    if (patch->rate >= 0) {
        if (patch->rate < 1 || patch->rate > P4_EFFECT_RATE_MAX)
            return refuse(why, capacity, "rate: %u is not 1 to %u", (unsigned)patch->rate, P4_EFFECT_RATE_MAX);
        put32(params + PARAMS_RATE, (uint32_t)patch->rate);
    }
    if (patch->duration) {
        if (patch->duration < -1 || patch->duration > (int)P4_EFFECT_DURATION_MAX)
            return refuse(why, capacity, "duration: %u is not endless or 1 to %u frames", (unsigned)patch->duration, P4_EFFECT_DURATION_MAX);
        put32(params + PARAMS_DURATION, patch->duration < 0 ? 0u : (uint32_t)patch->duration);
    }
    if (patch->local) {
        if (patch->local != 1 && patch->local != 2) return refuse(why, capacity, "local: %u is not 1 or 2", (unsigned)patch->local, 0);
        params[PARAMS_LOCAL] = patch->local == 1 ? 1u : 0u;
    }
    uint8_t *node_at = epl + u32at(epl + ROOT_NODE_TABLE) + (size_t)node * NODE_BYTES;
    if (patch->set & P4_EFFECT_SET_OFFSET) {
        for (unsigned i = 0; i < 3; ++i) {
            const float v = patch->offset[i];
            if (!(v >= -(float)P4_EFFECT_OFFSET_MAX && v <= (float)P4_EFFECT_OFFSET_MAX))
                return refuse(why, capacity, "offset: each axis is -%u to %u cm", P4_EFFECT_OFFSET_MAX, P4_EFFECT_OFFSET_MAX);
            putf(node_at + NODE_POSITION + 4u * i, v);
        }
    }
    if (patch->axis) {
        if (patch->axis != 1 && patch->axis != 2) return refuse(why, capacity, "axis: %u is not y or -y", (unsigned)patch->axis, 0);
        /* +Y: the identity; -Y: a half turn about X. */
        const float q[4] = {patch->axis == 1 ? 0.0f : 1.0f, 0.0f, 0.0f, patch->axis == 1 ? 1.0f : 0.0f};
        for (unsigned i = 0; i < 4; ++i) putf(node_at + NODE_ROTATION + 4u * i, q[i]);
    }
    if (patch->blend) {
        if (patch->blend != 1 && patch->blend != 2) return refuse(why, capacity, "blend: %u is not alpha or add", (unsigned)patch->blend, 0);
        put32(params + PARAMS_BLEND, (uint32_t)patch->blend);
    }
    if (patch->set & P4_EFFECT_SET_ALPHA) {
        if (patch->alpha < 0 || patch->alpha > 255) return refuse(why, capacity, "alpha: %u is not 0 to 255", (unsigned)patch->alpha, 0);
        put32(params + PARAMS_ALPHA, (uint32_t)patch->alpha);
    }
    if (patch->set & (P4_EFFECT_SET_SPEED | P4_EFFECT_SET_HEIGHT | P4_EFFECT_SET_RADIUS)) {
        /* A spiral has a rise speed, a height range and a (start, end) radius; a spark emitter a speed and a start radius (spread). */
        const uint32_t emitter = u32at(epl + source + SRC_ID);
        unsigned speed_at, height_at = 0, radius_at[2];
        if (emitter == 3u) { speed_at = SPIRAL_SPEED; height_at = SPIRAL_HEIGHT; radius_at[0] = SPIRAL_RADIUS; radius_at[1] = SPIRAL_END_RADIUS; }
        else if (emitter == 2u) { speed_at = SPARK_SPEED; radius_at[0] = SPARK_SPREAD; radius_at[1] = 0; }
        else return refuse(why, capacity, "speed, height and radius scale a spiral emitter, and speed and radius a spark emitter (node %u is neither)", node, 0);
        if ((patch->set & P4_EFFECT_SET_HEIGHT) && !height_at)
            return refuse(why, capacity, "height scales a spiral emitter only (node %u is a spark emitter)", node, 0);
        const struct { uint32_t bit; int value; unsigned at[2]; } scale[3] = {
            {P4_EFFECT_SET_SPEED, patch->speed, {speed_at, 0}}, {P4_EFFECT_SET_HEIGHT, patch->height, {height_at, 0}},
            {P4_EFFECT_SET_RADIUS, patch->radius, {radius_at[0], radius_at[1]}}};
        for (unsigned s = 0; s < 3; ++s) {
            if (!(patch->set & scale[s].bit)) continue;
            if (scale[s].value < 0 || scale[s].value > P4_EFFECT_SCALE_MAX)
                return refuse(why, capacity, "speed, height and radius are percents from 0 to %u", P4_EFFECT_SCALE_MAX, 0);
            for (unsigned k = 0; k < 2 && scale[s].at[k]; ++k)
                putf(params + scale[s].at[k], f32at(params + scale[s].at[k]) * (float)scale[s].value / 100.0f);
        }
    }
    if (patch->size >= 0) {
        if (patch->size < P4_EFFECT_SIZE_MIN || patch->size > P4_EFFECT_SIZE_MAX)
            return refuse(why, capacity, "size: %u is not a percent from %u", (unsigned)patch->size, P4_EFFECT_SIZE_MIN);
        /* start and end, then the middle keys the block's size mode uses. */
        const unsigned mode = params[PARAMS_SIZE_MODE];
        const unsigned size_keys[4] = {PARAMS_SIZE_START, PARAMS_SIZE_END, PARAMS_SIZE_FIRST, PARAMS_SIZE_SECOND};
        for (unsigned i = 0; i < 2u + mode; ++i) {
            uint8_t *at = params + size_keys[i];
            uint32_t bits = u32at(at);
            float value;
            memcpy(&value, &bits, sizeof value);
            value = value * (float)patch->size / 100.0f;
            memcpy(&bits, &value, sizeof bits);
            put32(at, bits);
        }
    }
    return p4_effect_validate(epl, size, why, capacity);
}
