/* Animation kits: the cooked form of one donor's borrowed animation set for one host character (src/platform/models/
 * p4model_retarget.h): the slot animations in the host's hierarchy as RtCompressedKeyFrames (the cooked-animation
 * records p4model.h defines, so the one RtAnim stream writer builds them), the donor's MODEL.TBL row bytes (hit
 * timing is table-driven) and the weapon grip. One little-endian blob; a damaged cache file is a miss. */
#include "p4model_retarget.h"
#include "p4pc/hostpath.h"
#include "p4pc/os.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HALF_SMALLEST 3.0517578125e-05f
#define HALF_LARGEST 1.99951171875f
#define KIT_FILE_MAX (64u * 1024u * 1024u)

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

static uint32_t crc32_of(const uint8_t *bytes, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* RtCompressedKeyFrame's 16-bit float, rounded to nearest (magnitudes outside 2^-15..2 clamp). */
static uint16_t pack_half(float x)
{
    uint32_t bits;
    memcpy(&bits, &x, sizeof bits);
    const uint32_t sign = (bits >> 16) & 0x8000u;
    float a = fabsf(x);
    if (!(a >= HALF_SMALLEST)) return (uint16_t)sign;
    if (a > HALF_LARGEST) a = HALF_LARGEST;
    memcpy(&bits, &a, sizeof bits);
    uint32_t exponent = (bits >> 23) - 112u, mantissa = ((bits & 0x7FFFFFu) + 0x800u) >> 12;
    if (mantissa == 0x800u) {
        mantissa = 0;
        ++exponent;
    }
    if (exponent > 15u) {
        exponent = 15u;
        mantissa = 0x7FFu;
    }
    return (uint16_t)(sign | exponent << 11 | mantissa);
}

typedef struct Blob {
    uint8_t *data;
    size_t size, cap;
    int failed;
} Blob;

static uint32_t blob_put(Blob *b, const void *bytes, size_t n)
{
    size_t at = (b->size + 3u) & ~(size_t)3u;
    if (b->failed || at + n > 0xFFFFFFF0u) {
        b->failed = 1;
        return 0;
    }
    if (at + n > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (cap < at + n) cap *= 2;
        uint8_t *grown = realloc(b->data, cap);
        if (!grown) {
            b->failed = 1;
            return 0;
        }
        b->data = grown;
        b->cap = cap;
    }
    memset(b->data + b->size, 0, at - b->size);
    if (n) memcpy(b->data + at, bytes, n);
    b->size = at + n;
    return (uint32_t)at;
}

/* Packs a host-node clip (tracks per host node, in node order) into the blob. */

/* The duration of a clip that is a whole number of 30 Hz frames, as a float no frame short of that count: retail stores
 * n * (1/30f) rounded up (Yu's 35-frame swing is 1.1666667f), the field attack waits for time / (1/30f) to reach the
 * table's end frame (FldEvent_Update state 1: (u32)(layer time / iGpffff8040) >= attack->endFrame) and the clip's time stops
 * at its duration, so a correctly rounded 35/30 (1.1666666f, a Golden clip's) divides to 34.999996 and the attack never ends:
 * the player is stuck in the swing. Durations that are not whole frames stay as they are. */
static float p4_kit_frame_exact_duration(double duration)
{
    const volatile float frame = 1.0f / 30.0f;
    float d = (float)duration;
    const double n = floor(duration * 30.0 + 0.5);
    if (n < 1.0 || fabs(duration * 30.0 - n) > 1e-3) return d;
    for (int i = 0; i < 4 && floorf(d / frame) < (float)n; ++i) d = nextafterf(d, 1e30f);
    return d;
}
static int add_animation(Blob *blob, const P4Rig *host, const P4RmdClip *clip, uint32_t slot, P4ModelCookedAnimation *record,
                         char *error, size_t error_size)
{
    const uint32_t nodes = host->nodes;
    float low[3] = {0, 0, 0}, high[3] = {0, 0, 0};
    int first = 1;
    for (uint32_t n = 0; n < nodes; ++n)
        for (uint32_t k = 0; k < clip->tracks[n].count; ++k)
            for (int a = 0; a < 3; ++a) {
                const float v = (float)clip->tracks[n].keys[k].t[a];
                if (first || v < low[a]) low[a] = v;
                if (first || v > high[a]) high[a] = v;
                if (a == 2) first = 0;
            }
    memset(record, 0, sizeof *record);
    record->layer = 0;
    record->slot = slot;
    record->duration = p4_kit_frame_exact_duration(clip->duration);
    record->tracks = nodes;
    for (int a = 0; a < 3; ++a) {
        const float half = (high[a] - low[a]) * 0.5f;
        record->translationOffset[a] = (low[a] + high[a]) * 0.5f;
        record->translationScale[a] = half > 1e-6f ? half : 1.0f;
    }
    P4ModelCookedTrack *tracks = calloc(nodes, sizeof *tracks);
    if (!tracks) return fail(error, error_size, "out of memory");
    for (uint32_t n = 0; n < nodes; ++n) {
        const P4RmdTrack *t = &clip->tracks[n];
        if (t->count < 2) {
            free(tracks);
            return fail(error, error_size, "slot %u node %d has fewer than two keys", (unsigned)slot, (int)host->nodeId[n]);
        }
        P4ModelCookedKey *keys = malloc(t->count * sizeof *keys);
        if (!keys) {
            free(tracks);
            return fail(error, error_size, "out of memory");
        }
        for (uint32_t k = 0; k < t->count; ++k) {
            P4ModelCookedKey *o = &keys[k];
            memset(o, 0, sizeof *o);
            o->time = k == 0 ? 0.0f : k + 1 == t->count ? record->duration : (float)t->keys[k].time;
            for (int a = 0; a < 4; ++a) o->rotation[a] = pack_half((float)t->keys[k].q[a]);
            for (int a = 0; a < 3; ++a)
                o->translation[a] = pack_half(((float)t->keys[k].t[a] - record->translationOffset[a]) / record->translationScale[a]);
        }
        tracks[n].nodeId = host->nodeId[n];
        tracks[n].keys = t->count;
        tracks[n].keysOffset = blob_put(blob, keys, t->count * sizeof *keys);
        free(keys);
    }
    record->tracksOffset = blob_put(blob, tracks, nodes * sizeof *tracks);
    free(tracks);
    return blob->failed ? fail(error, error_size, "the kit exceeds its size bound") : 0;
}

int p4_kit_cook(const P4KitInput *in, uint8_t **out, size_t *out_size, char *error, size_t error_size)
{
    *out = NULL;
    *out_size = 0;
    const P4Rig *host = in->hostRig;
    if (!in->source || strlen(in->source) != 64) return fail(error, error_size, "a kit needs a 64-character source hash");
    Blob blob;
    memset(&blob, 0, sizeof blob);
    P4KitHeader header;
    memset(&header, 0, sizeof header);
    blob_put(&blob, &header, sizeof header);
    P4ModelCookedAnimation records[P4_RMD_SLOTS_MAX];
    uint32_t count = 0;
    for (uint32_t slot = 0; slot < in->host->slotCount; ++slot) {
        /* a slot the host has no clip for (retail points it at the shared placeholder: slot 24, the guard stance every guarding unit
         * selects, among them) takes the donor's clip too */
        if (in->host->slots[slot].animation < 0 && !in->host->slots[slot].placeholder) continue;
        P4RmdClip donor, retargeted;
        char why[256];
        const int found = in->clip(in->user, slot, &donor, why, sizeof why);
        if (found < 0) {
            free(blob.data);
            return fail(error, error_size, "slot %u: %s", (unsigned)slot, why);
        }
        if (found) continue; /* the donor has no such clip: the host keeps its own */
        const int r = p4_retarget_clip(host, in->donorRig, &donor, &in->options, &retargeted, why, sizeof why);
        p4_rmd_clip_free(&donor);
        if (r) {
            free(blob.data);
            return fail(error, error_size, "slot %u: %s", (unsigned)slot, why);
        }
        const int added = add_animation(&blob, host, &retargeted, slot, &records[count], error, error_size);
        p4_rmd_clip_free(&retargeted);
        if (added) {
            free(blob.data);
            return -1;
        }
        ++count;
    }
    if (!count) {
        free(blob.data);
        return fail(error, error_size, "the donor has none of the host's animation slots");
    }
    header.animations = count;
    header.animationsOffset = blob_put(&blob, records, count * sizeof records[0]);
    int32_t ids[P4_RMD_NODES_MAX];
    for (uint32_t i = 0; i < host->nodes; ++i) ids[i] = host->nodeId[i];
    header.nodes = host->nodes;
    header.nodeIdsOffset = blob_put(&blob, ids, host->nodes * sizeof ids[0]);
    if (blob.failed) {
        free(blob.data);
        return fail(error, error_size, "the kit exceeds its size bound");
    }
    header.magic = P4_KIT_MAGIC;
    header.version = P4_KIT_VERSION;
    header.bytes = (uint32_t)blob.size;
    memcpy(header.source, in->source, 64);
    header.unit = in->unit;
    header.gripMode = in->gripMode;
    header.gripNode = in->gripNode;
    memcpy(header.gripMatrix, in->gripMatrix, sizeof header.gripMatrix);
    header.hasKind = in->hasKind ? 1u : 0u;
    header.kind = in->hasKind ? in->kind : 0u;
    if (in->row) {
        header.hasRow = 1;
        memcpy(header.row, in->row, P4_KIT_ROW_BYTES);
    }
    memcpy(blob.data, &header, sizeof header);
    header.bodyCrc = crc32_of(blob.data + 16, blob.size - 16); /* all but magic, version, size and the checksum itself */
    memcpy(blob.data + 12, &header.bodyCrc, 4);
    if (p4_kit_check(blob.data, blob.size)) {
        free(blob.data);
        return fail(error, error_size, "internal error: the kit fails its own check");
    }
    *out = blob.data;
    *out_size = blob.size;
    return 0;
}

static int span_ok(size_t size, uint32_t offset, uint64_t bytes)
{
    return offset % 4 == 0 && (uint64_t)offset + bytes <= size;
}

int p4_kit_check(const uint8_t *blob, size_t size)
{
    if (!blob || size < sizeof(P4KitHeader) || size > UINT32_MAX) return -1;
    const P4KitHeader *h = p4_kit_header(blob);
    if (h->magic != P4_KIT_MAGIC || h->version != P4_KIT_VERSION || h->bytes != size) return -1;
    if (h->source[64] || strlen(h->source) != 64) return -1;
    if (h->bodyCrc != crc32_of(blob + 16, size - 16)) return -1;
    if (h->gripMode > P4_KIT_GRIP_STATIC || !h->nodes || h->nodes > P4_RMD_NODES_MAX || !h->animations ||
        h->animations > P4_RMD_SLOTS_MAX)
        return -1;
    if (!span_ok(size, h->nodeIdsOffset, (uint64_t)h->nodes * 4) ||
        !span_ok(size, h->animationsOffset, (uint64_t)h->animations * sizeof(P4ModelCookedAnimation)))
        return -1;
    for (uint32_t i = 0; i < h->animations; ++i) {
        const P4ModelCookedAnimation *a = p4_kit_animation(blob, i);
        if (a->layer || a->slot >= P4_RMD_SLOTS_MAX || a->tracks != h->nodes || !(a->duration > 0.0f && a->duration < 1e6f) ||
            !span_ok(size, a->tracksOffset, (uint64_t)a->tracks * sizeof(P4ModelCookedTrack)))
            return -1;
        for (int k = 0; k < 3; ++k)
            if (!(fabsf(a->translationScale[k]) < 1e30f) || !(fabsf(a->translationOffset[k]) < 1e30f)) return -1;
        const P4ModelCookedTrack *tracks = (const P4ModelCookedTrack *)(const void *)(blob + a->tracksOffset);
        for (uint32_t t = 0; t < a->tracks; ++t) {
            if (tracks[t].keys < 2 || !span_ok(size, tracks[t].keysOffset, (uint64_t)tracks[t].keys * sizeof(P4ModelCookedKey)))
                return -1;
            const P4ModelCookedKey *keys = (const P4ModelCookedKey *)(const void *)(blob + tracks[t].keysOffset);
            if (keys[0].time != 0.0f || keys[tracks[t].keys - 1].time != a->duration) return -1;
            for (uint32_t k = 1; k < tracks[t].keys; ++k)
                if (!(keys[k].time >= keys[k - 1].time)) return -1;
        }
    }
    return 0;
}

size_t p4_kit_animation_stream(const uint8_t *blob, uint32_t i, uint8_t *out, size_t capacity, char *error, size_t error_size)
{
    const P4KitHeader *h = p4_kit_header(blob);
    return p4_model_animation_stream(blob, p4_kit_animation(blob, i), p4_kit_node_ids(blob), h->nodes, out, capacity, error,
                                     error_size);
}

static int cache_path(const char *directory, const char *source, const char *suffix, char *out, size_t capacity)
{
    if (!directory || !source || strlen(source) != 64) return -1;
    for (const char *p = source; *p; ++p)
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'))) return -1;
    int n = snprintf(out, capacity, "%s/%s%s", directory, source, suffix);
    return n > 0 && (size_t)n < capacity ? 0 : -1;
}

int p4_kit_cache_load(const char *directory, const char *source, uint8_t **out, size_t *out_size)
{
    char path[1200];
    *out = NULL;
    *out_size = 0;
    if (cache_path(directory, source, ".p4ak", path, sizeof path)) return -1;
    FILE *stream = p4_os_fopen_rb(path);
    if (!stream) return -1;
    long size = -1;
    if (fseek(stream, 0, SEEK_END) == 0) size = ftell(stream);
    if (size <= 0 || (unsigned long)size > KIT_FILE_MAX || fseek(stream, 0, SEEK_SET) != 0) {
        fclose(stream);
        return -1;
    }
    uint8_t *blob = malloc((size_t)size);
    if (!blob || fread(blob, 1, (size_t)size, stream) != (size_t)size) {
        free(blob);
        fclose(stream);
        return -1;
    }
    fclose(stream);
    if (p4_kit_check(blob, (size_t)size) || strcmp(p4_kit_header(blob)->source, source)) {
        free(blob);
        return -1;
    }
    *out = blob;
    *out_size = (size_t)size;
    return 0;
}

int p4_kit_cache_store(const char *directory, const uint8_t *blob, size_t size)
{
    char path[1200], temporary[1200];
    if (p4_kit_check(blob, size)) return -1;
    const char *source = p4_kit_header(blob)->source;
    if (cache_path(directory, source, ".p4ak", path, sizeof path) ||
        cache_path(directory, source, ".p4ak.tmp", temporary, sizeof temporary))
        return -1;
    if (p4_os_mkdir(directory) != 0 && errno != EEXIST) return -1;
    FILE *stream = p4_host_fopen(temporary, "wb");
    if (!stream) return -1;
    int failed = fwrite(blob, 1, size, stream) != size;
    if (fclose(stream) != 0) failed = 1;
    if (failed || p4_os_replace_file(temporary, path) != 0) {
        p4_host_remove(temporary);
        return -1;
    }
    return 0;
}
