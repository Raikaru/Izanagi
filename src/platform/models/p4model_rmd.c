/* Retail RMD reader for animation retargeting. See p4model_rmd.h. */
#include "p4model_rmd.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    CH_STRUCT = 0x01, CH_EXTENSION = 0x03, CH_FRAMELIST = 0x0E, CH_CLUMP = 0x10, CH_ANIMATION = 0x1B,
    PLUGIN_HANIM = 0x11E,
    RMD_PLACEHOLDER = 0xF0F00001u, RMD_NEXT_LAYER = 0xF0F00002u, RMD_ALIAS = 0xF0F00003u, RMD_NEXT_SLOT = 0xF0F00004u,
    RMD_ATTACH_TABLE = 0xF0F00006u, RMD_BASE_ANIMATION = 0xF0F00009u, RMD_BLEND_GROUP = 0xF0F000D0u, RMD_EFFECT = 0xF0F000E0u
};

static int fail(char *error, size_t size, const char *format, ...)
{
    if (error && size) {
        va_list args;
        va_start(args, format);
        vsnprintf(error, size, format, args);
        va_end(args);
    }
    return -1;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static float rdf(const uint8_t *p)
{
    uint32_t v = rd32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

typedef struct Chunk {
    uint32_t kind;
    size_t start, end;
} Chunk;

/* The chunks between start and end (12-byte headers: type, size, library id). Returns the count, or -1. */
static int chunk_list(const uint8_t *d, size_t start, size_t end, Chunk **out)
{
    size_t n = 0, cap = 16, at = start;
    Chunk *list = malloc(cap * sizeof *list);
    if (!list) return -1;
    while (at + 12 <= end) {
        uint32_t kind = rd32(d + at), size = rd32(d + at + 4);
        if ((uint64_t)at + 12 + size > end) {
            free(list);
            return -1;
        }
        if (n == cap) {
            Chunk *grown = realloc(list, cap * 2 * sizeof *list);
            if (!grown) {
                free(list);
                return -1;
            }
            list = grown;
            cap *= 2;
        }
        list[n++] = (Chunk){kind, at + 12, at + 12 + size};
        at += 12 + size;
    }
    *out = list;
    return (int)n;
}

void p4_rmd_free(P4Rmd *rmd)
{
    if (!rmd) return;
    free(rmd->frames);
    free(rmd->nodeId);
    free(rmd->nodeFrame);
    free(rmd->animationStart);
    free(rmd->animationEnd);
    free(rmd->attach);
    memset(rmd, 0, sizeof *rmd);
}

static int parse_clump(P4Rmd *rmd, size_t start, size_t end, char *error, size_t error_size)
{
    const uint8_t *d = rmd->data;
    Chunk *parts = NULL;
    int n = chunk_list(d, start, end, &parts);
    if (n < 2 || parts[0].kind != CH_STRUCT || parts[1].kind != CH_FRAMELIST) {
        free(parts);
        return fail(error, error_size, "the clump has no frame list");
    }
    Chunk *fparts = NULL;
    int fn = chunk_list(d, parts[1].start, parts[1].end, &fparts);
    free(parts);
    if (fn < 1 || fparts[0].kind != CH_STRUCT || fparts[0].end - fparts[0].start < 4) {
        free(fparts);
        return fail(error, error_size, "the frame list is malformed");
    }
    const uint32_t frames = rd32(d + fparts[0].start);
    if (frames > 4096u || fparts[0].end - fparts[0].start < 4 + (size_t)frames * 56 || (uint32_t)fn != 1 + frames) {
        free(fparts);
        return fail(error, error_size, "the frame list holds %u frames in %d chunks", (unsigned)frames, fn);
    }
    rmd->frames = calloc(frames ? frames : 1, sizeof *rmd->frames);
    if (!rmd->frames) {
        free(fparts);
        return fail(error, error_size, "out of memory");
    }
    rmd->frameCount = frames;
    int32_t root = -1;
    int32_t *rootIds = NULL;
    uint32_t rootNodes = 0;
    for (uint32_t i = 0; i < frames; ++i) {
        const uint8_t *p = d + fparts[0].start + 4 + (size_t)i * 56;
        P4RmdFrame *f = &rmd->frames[i];
        for (int k = 0; k < 9; ++k) f->rotation[k] = rdf(p + 4 * k);
        for (int k = 0; k < 3; ++k) f->position[k] = rdf(p + 36 + 4 * k);
        f->parent = (int32_t)rd32(p + 48);
        f->nodeId = -1;
        if (f->parent < -1 || f->parent >= (int32_t)frames) f->parent = -1;
        Chunk *plugins = NULL;
        if (fparts[1 + i].kind != CH_EXTENSION) continue;
        int pn = chunk_list(d, fparts[1 + i].start, fparts[1 + i].end, &plugins);
        for (int k = 0; k < pn; ++k) {
            if (plugins[k].kind != PLUGIN_HANIM || plugins[k].end - plugins[k].start < 12) continue;
            const uint8_t *h = d + plugins[k].start;
            f->nodeId = (int32_t)rd32(h + 4);
            const uint32_t count = rd32(h + 8);
            if (count && root < 0 && plugins[k].end - plugins[k].start >= 20 + (size_t)count * 12) {
                root = (int32_t)i;
                rootNodes = count;
                rootIds = malloc(count * sizeof *rootIds);
                if (!rootIds) {
                    free(plugins);
                    free(fparts);
                    return fail(error, error_size, "out of memory");
                }
                for (uint32_t m = 0; m < count; ++m) rootIds[m] = (int32_t)rd32(h + 20 + m * 12);
            }
        }
        free(plugins);
    }
    free(fparts);
    if (root < 0) {
        free(rootIds);
        return fail(error, error_size, "the clump has no HAnim hierarchy");
    }
    if (rootNodes > P4_RMD_NODES_MAX) {
        free(rootIds);
        return fail(error, error_size, "the HAnim hierarchy has %u nodes", (unsigned)rootNodes);
    }
    rmd->nodeId = rootIds;
    rmd->nodeCount = rootNodes;
    rmd->nodeFrame = calloc(rootNodes, sizeof *rmd->nodeFrame);
    if (!rmd->nodeFrame) return fail(error, error_size, "out of memory");
    for (uint32_t m = 0; m < rootNodes; ++m) {
        int32_t found = -1;
        for (uint32_t i = 0; i < frames && found < 0; ++i)
            if (rmd->frames[i].nodeId == rootIds[m]) found = (int32_t)i;
        if (found < 0) return fail(error, error_size, "HAnim node id %d has no frame", (int)rootIds[m]);
        rmd->nodeFrame[m] = (uint32_t)found;
    }
    return 0;
}

int p4_rmd_parse(const uint8_t *data, size_t size, P4Rmd *out, char *error, size_t error_size)
{
    P4Rmd rmd;
    memset(&rmd, 0, sizeof rmd);
    rmd.data = data;
    rmd.size = size;
    size_t cap = 64, offset = 0;
    rmd.animationStart = malloc(cap * sizeof *rmd.animationStart);
    rmd.animationEnd = malloc(cap * sizeof *rmd.animationEnd);
    if (!rmd.animationStart || !rmd.animationEnd) {
        p4_rmd_free(&rmd);
        return fail(error, error_size, "out of memory");
    }
    int clumps = 0;
    uint32_t layer = 0, slot = 0, blend_left = 0;
    int base_flag = 0;
    int32_t base_layers[4] = {0, 0, 0, 0};
    for (uint32_t i = 0; i < P4_RMD_SLOTS_MAX; ++i) rmd.slots[i] = (P4RmdSlot){-1, -1, 0};
    while (offset + 12 <= size) {
        const uint32_t kind = rd32(data + offset);
        uint32_t length = rd32(data + offset + 4);
        if (kind == 0) break;
        if (kind == RMD_EFFECT && offset + 12 + 20 <= size)
            length = 20 + rd32(data + offset + 12 + 12) + rd32(data + offset + 12 + 8); /* header, skip, payload */
        if ((uint64_t)offset + 12 + length > size) {
            p4_rmd_free(&rmd);
            return fail(error, error_size, "RMD chunk 0x%x at 0x%zx overruns the file", (unsigned)kind, offset);
        }
        const size_t start = offset + 12, end = start + length;
        P4RmdSlot *entry = layer == 0 && slot < P4_RMD_SLOTS_MAX ? &rmd.slots[slot] : NULL;
        switch (kind) {
        case CH_CLUMP:
            if (!clumps++ && parse_clump(&rmd, start, end, error, error_size)) {
                p4_rmd_free(&rmd);
                return -1;
            }
            break;
        case CH_ANIMATION:
            if (blend_left) {
                --blend_left;
            } else if (base_flag && layer < 4 && !base_layers[layer]) {
                base_layers[layer] = 1;
            } else if (entry) {
                entry->animation = (int32_t)rmd.animationCount;
            }
            if (rmd.animationCount == cap) {
                size_t *a = realloc(rmd.animationStart, cap * 2 * sizeof *a), *b = realloc(rmd.animationEnd, cap * 2 * sizeof *b);
                if (!a || !b) {
                    if (a) rmd.animationStart = a;
                    p4_rmd_free(&rmd);
                    return fail(error, error_size, "out of memory");
                }
                rmd.animationStart = a;
                rmd.animationEnd = b;
                cap *= 2;
            }
            rmd.animationStart[rmd.animationCount] = start;
            rmd.animationEnd[rmd.animationCount++] = end;
            break;
        case RMD_NEXT_SLOT: ++slot; break;
        case RMD_NEXT_LAYER: ++layer; slot = 0; break;
        case RMD_BASE_ANIMATION: base_flag = 1; break;
        case RMD_BLEND_GROUP: blend_left = 4; break;
        case RMD_ALIAS:
            if (entry && length >= 2) entry->alias = rd16(data + start);
            break;
        case RMD_PLACEHOLDER:
            if (entry) entry->placeholder = 1;
            break;
        case RMD_ATTACH_TABLE:
            if (!rmd.attach && length >= 2) {
                uint32_t count = rd16(data + start);
                if (2 + (size_t)count * 72 > length) {
                    p4_rmd_free(&rmd);
                    return fail(error, error_size, "the attach table is truncated");
                }
                rmd.attach = calloc(count ? count : 1, sizeof *rmd.attach);
                if (!rmd.attach) {
                    p4_rmd_free(&rmd);
                    return fail(error, error_size, "out of memory");
                }
                rmd.attachCount = count;
                for (uint32_t k = 0; k < count; ++k) {
                    const uint8_t *p = data + start + 2 + (size_t)k * 72;
                    rmd.attach[k].id = (int32_t)rd32(p);
                    rmd.attach[k].node = (int32_t)rd32(p + 4);
                    for (int m = 0; m < 16; ++m) rmd.attach[k].matrix[m] = rdf(p + 8 + 4 * m);
                }
            }
            break;
        default: break;
        }
        offset = end;
    }
    for (uint32_t i = 0; i < P4_RMD_SLOTS_MAX; ++i) {
        const P4RmdSlot *s = &rmd.slots[i];
        if (s->animation >= 0 || s->alias >= 0 || s->placeholder) rmd.slotCount = i + 1;
    }
    if (!clumps) {
        p4_rmd_free(&rmd);
        return fail(error, error_size, "the RMD has no clump");
    }
    *out = rmd;
    return 0;
}

const P4RmdAttach *p4_rmd_attach(const P4Rmd *rmd, int32_t id)
{
    for (uint32_t i = 0; i < rmd->attachCount; ++i)
        if (rmd->attach[i].id == id) return &rmd->attach[i];
    return NULL;
}

int32_t p4_rmd_node_index(const P4Rmd *rmd, int32_t nodeId)
{
    for (uint32_t i = 0; i < rmd->nodeCount; ++i)
        if (rmd->nodeId[i] == nodeId) return (int32_t)i;
    return -1;
}

/* RtCompressedKeyFrame's 16-bit float: sign, a 4-bit exponent biased to 2^-15..2^0, an 11-bit mantissa. */
static float unpack_half(uint16_t v)
{
    uint32_t bits = (uint32_t)(v & 0x8000u) << 16;
    if (v & 0x7FFFu) bits |= (((uint32_t)(v & 0x7800u) << 12) + 0x38000000u) | ((uint32_t)(v & 0x07FFu) << 12);
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

void p4_rmd_clip_free(P4RmdClip *clip)
{
    if (!clip) return;
    for (uint32_t i = 0; clip->tracks && i < clip->nodes; ++i) free(clip->tracks[i].keys);
    free(clip->tracks);
    memset(clip, 0, sizeof *clip);
}

static int key_order(const void *a, const void *b)
{
    const double x = ((const P4RmdKey *)a)->time, y = ((const P4RmdKey *)b)->time;
    return x < y ? -1 : x > y ? 1 : 0;
}

int p4_rmd_clip(const P4Rmd *rmd, uint32_t index, P4RmdClip *out, char *error, size_t error_size)
{
    memset(out, 0, sizeof *out);
    if (index >= rmd->animationCount) return fail(error, error_size, "no animation %u", (unsigned)index);
    const uint8_t *d = rmd->data + rmd->animationStart[index];
    const size_t length = rmd->animationEnd[index] - rmd->animationStart[index];
    const uint32_t nodes = rmd->nodeCount;
    if (length < 20 || !nodes) return fail(error, error_size, "animation %u is truncated", (unsigned)index);
    const uint32_t scheme = rd32(d + 4), count = rd32(d + 8);
    const size_t stride = scheme == 1 ? 36 : scheme == 2 ? 22 : 0;
    if (!stride) return fail(error, error_size, "animation %u: RtAnim type 0x%x is not an HAnim keyframe scheme", (unsigned)index, (unsigned)scheme);
    if (count < 2u * nodes || (uint64_t)count * stride + 20 + (scheme == 2 ? 24 : 0) != length)
        return fail(error, error_size, "animation %u: %u keyframes do not fit %zu bytes for %u nodes", (unsigned)index, (unsigned)count, length, (unsigned)nodes);
    const double unit = scheme == 1 ? 36.0 : 24.0;
    float offset[3] = {0, 0, 0}, scale[3] = {1, 1, 1};
    if (scheme == 2) {
        const uint8_t *tail = d + 20 + (size_t)count * 22;
        for (int k = 0; k < 3; ++k) {
            offset[k] = rdf(tail + 4 * k);
            scale[k] = rdf(tail + 12 + 4 * k);
        }
    }
    P4RmdClip clip;
    memset(&clip, 0, sizeof clip);
    clip.duration = rdf(d + 16);
    clip.flags = rd32(d + 12);
    clip.nodes = nodes;
    clip.tracks = calloc(nodes, sizeof *clip.tracks);
    uint32_t *node_of = malloc(count * sizeof *node_of), *per = calloc(nodes, sizeof *per);
    P4RmdKey *keys = malloc((size_t)count * sizeof *keys);
    if (!clip.tracks || !node_of || !per || !keys) {
        free(clip.tracks);
        free(node_of);
        free(per);
        free(keys);
        return fail(error, error_size, "out of memory");
    }
    int bad = 0;
    for (uint32_t i = 0; i < count && !bad; ++i) {
        const uint8_t *p = d + 20 + (size_t)i * stride;
        P4RmdKey *k = &keys[i];
        int32_t prev;
        k->time = rdf(p);
        if (scheme == 1) {
            for (int a = 0; a < 4; ++a) k->q[a] = rdf(p + 4 + 4 * a);
            for (int a = 0; a < 3; ++a) k->t[a] = rdf(p + 20 + 4 * a);
            prev = (int32_t)rd32(p + 32);
        } else {
            for (int a = 0; a < 4; ++a) k->q[a] = unpack_half(rd16(p + 4 + 2 * a));
            for (int a = 0; a < 3; ++a) k->t[a] = (float)((float)(unpack_half(rd16(p + 12 + 2 * a)) * scale[a]) + offset[a]);
            prev = (int32_t)rd32(p + 18);
        }
        if (i < 2u * nodes) {
            node_of[i] = i % nodes;
        } else {
            const double idx = prev / unit;
            if (prev < 0 || idx != floor(idx) || (uint32_t)idx >= i) bad = 1;
            else node_of[i] = node_of[(uint32_t)idx];
        }
        if (!bad) ++per[node_of[i]];
    }
    if (bad) {
        free(clip.tracks);
        free(node_of);
        free(per);
        free(keys);
        return fail(error, error_size, "animation %u: a keyframe names a bad previous keyframe", (unsigned)index);
    }
    for (uint32_t n = 0; n < nodes; ++n) {
        clip.tracks[n].keys = malloc((per[n] ? per[n] : 1) * sizeof(P4RmdKey));
        if (!clip.tracks[n].keys) {
            p4_rmd_clip_free(&clip);
            free(node_of);
            free(per);
            free(keys);
            return fail(error, error_size, "out of memory");
        }
    }
    for (uint32_t i = 0; i < count; ++i) {
        P4RmdTrack *t = &clip.tracks[node_of[i]];
        t->keys[t->count++] = keys[i];
    }
    for (uint32_t n = 0; n < nodes; ++n) qsort(clip.tracks[n].keys, clip.tracks[n].count, sizeof(P4RmdKey), key_order);
    free(node_of);
    free(per);
    free(keys);
    *out = clip;
    return 0;
}

int p4_pack_member(const uint8_t *pack, size_t size, const char *name, const uint8_t **payload, size_t *payload_size)
{
    size_t at = 0;
    while (at + 256 <= size) {
        char head[253];
        memcpy(head, pack + at, 252);
        head[252] = 0;
        if (!head[0]) return -1;
        const uint32_t n = rd32(pack + at + 252);
        if ((uint64_t)at + 256 + n > size) return -1;
        const char *a = head, *b = name;
        for (;; ++a, ++b) {
            int x = (unsigned char)*a, y = (unsigned char)*b;
            if (x >= 'a' && x <= 'z') x -= 32;
            if (y >= 'a' && y <= 'z') y -= 32;
            if (x != y) break;
            if (!x) {
                *payload = pack + at + 256;
                *payload_size = n;
                return 0;
            }
        }
        at = (at + 256 + n + 63) / 64 * 64;
    }
    return -1;
}
