/* [resource-effect owner:key]: an effect block attached to a disc model (docs/modding/models.md "Model effects").
 * Same admission pattern as resource-model (mod_models_boot.c): bounded lowercase owner:key, explicit nonzero
 * revision, contained files read through issued file plans, a cosmetic claim, refusals that name the declaration
 * and the reason, later selected package wins a shared key or target. Early CPU preparation resolves the source,
 * applies the patches and validates the block (src/platform/models/p4model_effect.c); the runtime phase freezes the
 * table the model loader consults. A block taken from the disc lives only in memory: it is never written anywhere. */
#include "p4pc/mod_effects.h"
#include "p4pc/mod_models.h"
#include "p4pc/mod_setting_gate.h"
#include "p4pc/game_mode.h"
#include "p4pc/gmem.h"
#include "p4pc/vfs_source.h"
#include "../models/p4model_effect.h"
#include "file_index.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EFFECT_KEY_MAX 256
#define EFFECT_PLANS_MAX 4
#define SOURCE_FILE_MAX (32u << 20) /* a retail PAC read to find one member */

typedef struct EffectInput {
    char owner[64], key[96];
    uint32_t revision;
    char replaces[EFFECT_KEY_MAX]; /* canonical disc key of the target model */
    const P4PackageProvider *provider;
    char file[EFFECT_KEY_MAX];     /* actual contained file key, or the disc source text */
    P4PackageFilePlan *plans[EFFECT_PLANS_MAX];
    size_t plan_count;
    uint8_t *epl;
    uint32_t length, flags;
    uint16_t first, last;
} EffectInput;

typedef struct EffectEntry {
    char replaces[EFFECT_KEY_MAX];
    char name[96];
    char provider[64];
    uint8_t *epl;
    uint32_t length, flags;
    uint16_t first, last;
    uint32_t guest; /* the copy the model loader hands to the engine: guest memory, made on first use */
} EffectEntry;

static EffectInput *prepared;
static size_t prepared_count, prepared_capacity;
static EffectEntry *table;
static size_t table_count;
static int table_active;

/* ------------------------------------------------------------------------------------------------
 * Table */

static int key_compare(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y || !x) return x - y;
    }
}

int p4_model_effects_active(void)
{
    return table_active;
}

static EffectEntry *entry_find(const char *key)
{
    if (!table_active || !key) return NULL;
    for (size_t i = 0; i < table_count; ++i)
        if (!key_compare(table[i].replaces, key)) return &table[i];
    return NULL;
}

int p4_model_effect_find(const char *key, const uint8_t **bytes, uint32_t *length, uint16_t *first, uint16_t *last,
                         uint32_t *flags, const char **name, const char **provider)
{
    const EffectEntry *e = entry_find(key);
    if (!e) return 0;
    if (bytes) *bytes = e->epl;
    if (length) *length = e->length;
    if (first) *first = e->first;
    if (last) *last = e->last;
    if (flags) *flags = e->flags;
    if (name) *name = e->name;
    if (provider) *provider = e->provider;
    return 1;
}

/* The model object's effect list pointer (Model.effects, a guest address; decomp mdlManager.c). */
#define MODEL_EFFECTS 0x2CCu

/* Decomp effect-list calls (src/Graphics/Model/mdlEffect.c): the list is a 4-byte head cell holding the newest node;
 * AppendBlock copies the block into a node of its own, AppendNode shares it under another attach id. */
extern uint32_t mdlEffectListCreate(void);
extern uint32_t *mdlEffectListAppendBlock(uint32_t **list, int32_t source, uint32_t size, uint16_t matrixIndex, uint32_t flags);
extern uint32_t *mdlEffectListAppendNode(uint32_t *list, uint32_t *sourceNode, uint16_t matrixIndex);

void p4_model_effect_attach(const void *model, const char *key)
{
    EffectEntry *e = entry_find(key);
    if (!e || !model) return;
    uint8_t *object = (uint8_t *)model;
    if (P4_G32(P4_H2G(object + MODEL_EFFECTS))) return; /* it already has an effect list: attach once */
    if (!e->guest) {
        /* mdlEffectListAppendBlock copies the block out of this memory; the engine addresses it as a guest
         * address, so the table's host bytes are placed in port-owned guest storage once. */
        e->guest = p4_gport_alloc(e->length, 16);
        if (!e->guest) return;
        memcpy(P4_G2H(e->guest), e->epl, e->length);
    }
    const uint32_t list = mdlEffectListCreate();
    P4_G32(P4_H2G(object + MODEL_EFFECTS)) = list;
    uint32_t **head = (uint32_t **)P4_G2H(list);
    uint32_t *node = mdlEffectListAppendBlock(head, (int32_t)e->guest, e->length, e->first, e->flags);
    for (uint32_t slot = (uint32_t)e->first + 1u; slot < (uint32_t)e->last + 1u; ++slot)
        mdlEffectListAppendNode((uint32_t *)head, node, (uint16_t)slot);
}

void p4_model_effects_session_end(void)
{
    for (size_t i = 0; i < table_count; ++i) free(table[i].epl);
    free(table);
    table = NULL;
    table_count = 0;
    table_active = 0;
}

/* ------------------------------------------------------------------------------------------------
 * Declarations */

static int identifier(const char *text, size_t size)
{
    if (!text || !size || text[0] == '.' || text[size - 1] == '.') return 0;
    for (size_t i = 0; i < size; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static int qualified(const char *key, char owner[64])
{
    if (!key) return 0;
    const char *colon = strchr(key, ':');
    if (!colon || colon == key || !colon[1] || strchr(colon + 1, ':')) return 0;
    size_t owner_size = (size_t)(colon - key), key_size = strlen(key);
    if (owner_size >= 64 || key_size >= 96 || !identifier(key, owner_size) ||
        !identifier(colon + 1, key_size - owner_size - 1))
        return 0;
    memcpy(owner, key, owner_size);
    owner[owner_size] = 0;
    return 1;
}

static int decimal(const char *text, uint32_t *out)
{
    if (!text || !*text) return 0;
    uint32_t value = 0;
    do {
        unsigned char c = (unsigned char)*text++;
        if (c < '0' || c > '9' || value > (UINT32_MAX - (c - '0')) / 10u) return 0;
        value = value * 10u + c - '0';
    } while (*text);
    *out = value;
    return 1;
}

/* A declaration that cannot be applied (a knob out of range, a missing source, an invalid block) drops only that effect:
 * refuse() records the reason in soft_message, prepare() logs it and goes on with the rest of the package. Only a
 * failure that is not the declaration's fault (memory, the package's own capability claim) refuses the whole package
 * (refuse_hard). */
static char soft_message[640];
static int hard_refusal;

static void refusal_text(char message[640], const char *key, const char *file, const char *why)
{
    if (file)
        snprintf(message, 640, "resource-effect %.95s (%.160s): %.360s", key ? key : "?", file, why);
    else
        snprintf(message, 640, "resource-effect %.95s: %.360s", key ? key : "?", why);
}

static int refuse(const P4PackageProvider *provider, const char *key, const char *file, const char *why)
{
    (void)provider;
    refusal_text(soft_message, key, file, why);
    return -1;
}

static int refuse_hard(const P4PackageProvider *provider, const char *key, const char *file, const char *why)
{
    char message[640];
    refusal_text(message, key, file, why);
    hard_refusal = 1;
    p4_package_provider_refuse(provider, message);
    return -1;
}

static const char *actual_file(const P4PackageProvider *provider, const char *path)
{
    size_t first = 0, last = p4_package_provider_files_count(provider);
    while (first < last) {
        size_t middle = first + (last - first) / 2;
        const char *actual;
        int directory;
        if (p4_package_provider_file(provider, middle, &actual, &directory)) return NULL;
        int order = p4_package_key_compare(actual, path);
        if (!order) return directory ? NULL : actual;
        if (order < 0) first = middle + 1;
        else last = middle;
    }
    return NULL;
}

static void input_release(EffectInput *input)
{
    for (size_t i = 0; i < input->plan_count; ++i) p4_package_file_plan_release(input->plans[i]);
    free(input->epl);
    memset(input, 0, sizeof *input);
}

static void prepared_clear(void)
{
    for (size_t i = 0; i < prepared_count; ++i) input_release(&prepared[i]);
    free(prepared);
    prepared = NULL;
    prepared_count = prepared_capacity = 0;
}

/* A disc path (the disc, else the developer tree P4PC_OVERRIDE_DIR that stands in for it in fixtures) and the
 * pack member after '#', if any: the canonical container-qualified key (`out`, member spelled as the pack records
 * it) and, when `bytes` is given, the file's or the member's bytes. 0, or -1 with a reason. */
static int resolve_disc(const char *text, char out[EFFECT_KEY_MAX], uint8_t **bytes, size_t *size, int want_member_only,
                        char *why, size_t why_size)
{
    char path[EFFECT_KEY_MAX];
    const char *hash = strchr(text, '#');
    size_t length = hash ? (size_t)(hash - text) : strlen(text);
    if (!length || length >= sizeof path) {
        snprintf(why, why_size, "name a disc RMD or PAC#member key");
        return -1;
    }
    memcpy(path, text, length);
    path[length] = 0;
    P4VfsSourcePlan *plan = NULL;
    int found = vfs_source_plan_acquire(P4_VFS_DISC, path, &plan);
    if (found > 0) found = vfs_source_plan_acquire(P4_VFS_DEVELOPER, path, &plan);
    if (found) {
        snprintf(why, why_size, found > 0 ? "%s: not on the disc" : "%s: the disc cannot be read", path);
        return -1;
    }
    const P4VfsSourceInfo *info = vfs_source_plan_info(plan);
    snprintf(out, EFFECT_KEY_MAX, "%s", info->key);
    int result = 0;
    uint64_t start = 0, count = info->size;
    if (hash) {
        /* A flat pack: 252-byte name, u32 size, payload, next entry on a 64-byte boundary. */
        const char *member = hash + 1;
        uint64_t offset = 0;
        int matched = 0;
        while (!matched && offset + 256 <= info->size) {
            uint8_t head[256];
            if (vfs_source_plan_read_at(plan, offset, head, sizeof head)) break;
            head[251] = 0;
            if (!head[0]) break;
            uint32_t entry = (uint32_t)head[252] | (uint32_t)head[253] << 8 | (uint32_t)head[254] << 16 | (uint32_t)head[255] << 24;
            if (!key_compare((const char *)head, member)) {
                size_t used = strlen(out);
                snprintf(out + used, EFFECT_KEY_MAX - used, "#%s", (const char *)head);
                start = offset + 256;
                count = entry;
                matched = 1;
                break;
            }
            offset = (offset + 256 + entry + 63) / 64 * 64;
        }
        if (!matched || start + count > info->size) {
            snprintf(why, why_size, "%s: the pack has no member %s", path, member);
            result = -1;
        }
    } else if (!want_member_only) {
        size_t n = strlen(out);
        if (n < 4 || key_compare(out + n - 4, ".RMD")) {
            snprintf(why, why_size, "%s: a model is an .RMD file or a PAC#member", out);
            result = -1;
        }
    }
    if (!result && bytes) {
        uint8_t *data = count && count <= SOURCE_FILE_MAX ? malloc((size_t)count) : NULL;
        if (!data || vfs_source_plan_read_at(plan, start, data, (size_t)count)) {
            free(data);
            snprintf(why, why_size, "%s: cannot read it (at most %u MiB)", path, (unsigned)(SOURCE_FILE_MAX >> 20));
            result = -1;
        } else {
            *bytes = data;
            *size = (size_t)count;
        }
    }
    vfs_source_plan_release(plan);
    return result;
}

static int read_package_whole(const P4PackageProvider *provider, const char *actual, EffectInput *input, uint8_t **data,
                              size_t *size)
{
    P4PackageFile *stream = NULL;
    if (p4_package_file_open(provider, actual, P4_EFFECT_BLOCK_MAX, &stream)) return -1;
    uint64_t length = p4_package_file_size(stream);
    P4PackageFilePlan *plan = NULL;
    uint8_t *bytes = length && length <= P4_EFFECT_BLOCK_MAX ? malloc((size_t)length) : NULL;
    int failed = !bytes || input->plan_count >= EFFECT_PLANS_MAX || p4_package_file_plan_acquire(stream, &plan) ||
                 p4_package_file_read_at(stream, 0, bytes, (size_t)length);
    if (p4_package_file_close(stream)) failed = 1;
    if (failed) {
        if (plan) p4_package_file_plan_release(plan);
        free(bytes);
        return -1;
    }
    input->plans[input->plan_count++] = plan;
    *data = bytes;
    *size = (size_t)length;
    return 0;
}

/* "RRGGBB[,RRGGBB...]" to the patch's colour keys. */
static int parse_colors(const char *text, P4EffectNodePatch *patch)
{
    patch->colorCount = 0;
    while (*text) {
        if (patch->colorCount >= P4_EFFECT_COLORS) return 0;
        uint32_t v = 0;
        for (int i = 0; i < 6; ++i) {
            char c = text[i];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return 0;
            v = v << 4 | (uint32_t)d;
        }
        unsigned k = patch->colorCount++;
        patch->colors[k][0] = (uint8_t)(v >> 16);
        patch->colors[k][1] = (uint8_t)(v >> 8);
        patch->colors[k][2] = (uint8_t)v;
        text += 6;
        if (*text == ',') ++text;
        else if (*text) return 0;
    }
    return patch->colorCount != 0;
}

/* "x,y,z": three finite decimal numbers (centimetres). */
static int parse_offset(const char *text, float out[3])
{
    for (unsigned i = 0; i < 3; ++i) {
        char *end;
        if (!*text || (*text != '-' && *text != '+' && *text != '.' && (*text < '0' || *text > '9'))) return 0;
        const double v = strtod(text, &end);
        if (end == text || !(v == v) || v < -1e6 || v > 1e6) return 0;
        out[i] = (float)v;
        text = end;
        if (i < 2) { if (*text != ',') return 0; ++text; }
    }
    return !*text;
}

static int prepare_effect(const P4PackageProvider *provider, const P4PackageField *fields, size_t count)
{
    const P4PackageInfo *info = p4_package_provider_info(provider);
    const char *key = fields[0].argument, *file = NULL, *source = NULL, *schema = NULL, *revision = NULL, *replaces = NULL,
               *helper = NULL, *block = NULL, *scope = NULL;
    EffectInput input;
    memset(&input, 0, sizeof input);
    if (!info || !p4_package_provider_selected(provider) || !qualified(key, input.owner))
        return refuse(provider, key, NULL, "expected a bounded lowercase owner:key");
    size_t gates = 0;
    P4EffectNodePatch patches[P4_EFFECT_NODES_MAX];
    int touched[P4_EFFECT_NODES_MAX] = {0};
    for (size_t n = 0; n < P4_EFFECT_NODES_MAX; ++n) patches[n] = P4_EFFECT_PATCH_NONE;
    for (size_t i = 0; i < count; ++i) {
        const char *k = fields[i].key, *v = fields[i].value;
        unsigned node;
        char rest[16];
        if (!strcmp(k, "file")) file = v;
        else if (!strcmp(k, "source")) source = v;
        else if (!strcmp(k, "schema")) schema = v;
        else if (!strcmp(k, "revision")) revision = v;
        else if (!strcmp(k, "replaces")) replaces = v;
        else if (!strcmp(k, "helper")) helper = v;
        else if (!strcmp(k, "block")) block = v;
        else if (!strcmp(k, "scope")) scope = v;
        else if (!strcmp(k, P4_MOD_SETTING_GATE_FIELD)) ++gates; /* evaluated by prepare() */
        else if (sscanf(k, "node%u.%15s", &node, rest) == 2 && node < P4_EFFECT_NODES_MAX && strlen(k) < 24) {
            uint32_t number;
            touched[node] = 1;
            if (!strcmp(rest, "colors")) {
                if (!parse_colors(v, &patches[node]))
                    return refuse(provider, key, NULL, "nodeN.colors is one to four RRGGBB hex colours separated by commas");
            } else if (!strcmp(rest, "texture")) {
                if (!decimal(v, &number) || number >= P4_EFFECT_TEXTURES)
                    return refuse(provider, key, NULL, "nodeN.texture is an effect texture index from 0 to 21");
                patches[node].texture = (int)number;
            } else if (!strcmp(rest, "life")) {
                if (!decimal(v, &number) || number < 1 || number > P4_EFFECT_LIFE_MAX)
                    return refuse(provider, key, NULL, "nodeN.life is a particle lifetime of 1 to 240 frames");
                patches[node].life = (int)number;
            } else if (!strcmp(rest, "rate")) {
                if (!decimal(v, &number) || number < 1 || number > P4_EFFECT_RATE_MAX)
                    return refuse(provider, key, NULL, "nodeN.rate is 1 to 8 particles per frame");
                patches[node].rate = (int)number;
            } else if (!strcmp(rest, "local")) {
                if (!strcmp(v, "true")) patches[node].local = 1;
                else if (!strcmp(v, "false")) patches[node].local = 2;
                else return refuse(provider, key, NULL, "nodeN.local is true (follows the weapon) or false (world space)");
            } else if (!strcmp(rest, "offset")) {
                if (!parse_offset(v, patches[node].offset))
                    return refuse(provider, key, NULL, "nodeN.offset is x,y,z in centimetres");
                patches[node].set |= P4_EFFECT_SET_OFFSET;
            } else if (!strcmp(rest, "axis")) {
                if (!strcmp(v, "y")) patches[node].axis = 1;
                else if (!strcmp(v, "-y")) patches[node].axis = 2;
                else return refuse(provider, key, NULL, "nodeN.axis is y or -y");
            } else if (!strcmp(rest, "blend")) {
                if (!strcmp(v, "alpha")) patches[node].blend = 1;
                else if (!strcmp(v, "add")) patches[node].blend = 2;
                else return refuse(provider, key, NULL, "nodeN.blend is alpha or add");
            } else if (!strcmp(rest, "alpha")) {
                if (!decimal(v, &number) || number > 255) return refuse(provider, key, NULL, "nodeN.alpha is 0 to 255");
                patches[node].alpha = (int)number;
                patches[node].set |= P4_EFFECT_SET_ALPHA;
            } else if (!strcmp(rest, "speed") || !strcmp(rest, "height") || !strcmp(rest, "radius")) {
                if (!decimal(v, &number) || number > P4_EFFECT_SCALE_MAX)
                    return refuse(provider, key, NULL, "nodeN.speed, nodeN.height and nodeN.radius are percents from 0 to 400");
                if (rest[0] == 's') { patches[node].speed = (int)number; patches[node].set |= P4_EFFECT_SET_SPEED; }
                else if (rest[0] == 'h') { patches[node].height = (int)number; patches[node].set |= P4_EFFECT_SET_HEIGHT; }
                else { patches[node].radius = (int)number; patches[node].set |= P4_EFFECT_SET_RADIUS; }
            } else if (!strcmp(rest, "duration")) {
                if (!strcmp(v, "endless")) patches[node].duration = -1;
                else if (decimal(v, &number) && number >= 1 && number <= P4_EFFECT_DURATION_MAX) patches[node].duration = (int)number;
                else return refuse(provider, key, NULL, "nodeN.duration is endless or 1 to 3600 frames");
            } else if (!strcmp(rest, "size")) {
                if (!decimal(v, &number) || number < P4_EFFECT_SIZE_MIN || number > P4_EFFECT_SIZE_MAX)
                    return refuse(provider, key, NULL, "nodeN.size is a sprite size of 10 to 400 percent");
                patches[node].size = (int)number;
            } else {
                return refuse(provider, key, NULL, "unknown declaration field");
            }
        } else {
            return refuse(provider, key, file, "unknown declaration field");
        }
    }
    uint32_t schema_number, helper_number = 0, helper_last = 0, block_number = 0;
    /* helper = N, or N..M: the same effect on every attach id from N to M (at most 8 of them). */
    int helper_ok = 0;
    if (helper) {
        char first_text[8], last_text[8];
        const char *dots = strstr(helper, "..");
        if (!dots) helper_ok = decimal(helper, &helper_number) && helper_number <= 4095, helper_last = helper_number;
        else if (dots - helper > 0 && dots - helper < (int)sizeof first_text && strlen(dots + 2) > 0 && strlen(dots + 2) < sizeof last_text) {
            memcpy(first_text, helper, (size_t)(dots - helper)); first_text[dots - helper] = 0;
            snprintf(last_text, sizeof last_text, "%s", dots + 2);
            helper_ok = decimal(first_text, &helper_number) && decimal(last_text, &helper_last) && helper_last <= 4095 &&
                helper_last >= helper_number && helper_last - helper_number < 8;
        }
    }
    if (gates > 1 || !schema || !decimal(schema, &schema_number) || schema_number != 1 ||
        !decimal(revision, &input.revision) || !input.revision || !replaces ||
        !helper_ok ||
        (!!file + !!source) != 1 || (block && !source) || (block && !decimal(block, &block_number)) || block_number > 15 ||
        (scope && strcmp(scope, "model")))
        return refuse(provider, key, file,
                      "requires schema=1, nonzero revision, replaces, helper=0..4095 (or N..M, at most 8 ids) and exactly one of source=disc:... "
                      "(with an optional block=N) or file=; scope, when given, is model");
    char why[320];
    snprintf(input.key, sizeof input.key, "%s", key);
    input.provider = provider;
    if (p4_game_mode() == P4_GAME_MODE_GOLDEN) {
        /* The Golden path has no PS2 model loader to attach to: accepted, inert. */
        fprintf(stderr, "p4pc: resource-effect %s: inert in Golden mode (the PS2 model loader does not run)\n", key);
        return 0;
    }
    if (resolve_disc(replaces, input.replaces, NULL, NULL, 0, why, sizeof why)) return refuse(provider, key, file, why);
    uint8_t *data = NULL;
    size_t size = 0;
    if (source) {
        if (strncmp(source, "disc:", 5) || !source[5])
            return refuse(provider, key, NULL, "source must be disc:<container path>[#member]");
        char canonical[EFFECT_KEY_MAX];
        if (resolve_disc(source + 5, canonical, &data, &size, 1, why, sizeof why)) return refuse(provider, key, source, why);
        snprintf(input.file, sizeof input.file, "%s", canonical);
        const uint8_t *payload;
        uint32_t length;
        if (p4_effect_chunk_find(data, size, block_number, &payload, &length, &input.first, &input.last, &input.flags)) {
            free(data);
            return refuse(provider, key, source, "the source has no effect block with that block= number");
        }
        input.epl = malloc(length);
        if (!input.epl) {
            free(data);
            return refuse_hard(provider, key, source, "resource metadata budget exhausted");
        }
        memcpy(input.epl, payload, length);
        input.length = length;
        free(data);
    } else {
        const char *actual = actual_file(provider, file);
        if (!actual || strlen(actual) >= sizeof input.file)
            return refuse(provider, key, file, "contained indexed source is missing or its key is too long");
        snprintf(input.file, sizeof input.file, "%s", actual);
        if (read_package_whole(provider, actual, &input, &data, &size)) {
            input_release(&input);
            return refuse(provider, key, file, "cannot read it within 16 KiB");
        }
        input.epl = data;
        input.length = (uint32_t)size;
    }
    if (p4_effect_validate(input.epl, input.length, why, sizeof why)) {
        input_release(&input);
        return refuse(provider, key, source ? source : file, why);
    }
    for (unsigned n = 0; n < P4_EFFECT_NODES_MAX; ++n) {
        if (!touched[n]) continue;
        if (n >= p4_effect_node_count(input.epl)) {
            input_release(&input);
            return refuse(provider, key, NULL, "a nodeN field names a node the effect does not have");
        }
        if (p4_effect_patch(input.epl, input.length, n, &patches[n], why, sizeof why)) {
            input_release(&input);
            return refuse(provider, key, NULL, why);
        }
    }
    /* The declared attach id replaces the chunk's own first/last: one helper. */
    input.first = (uint16_t)helper_number;
    input.last = (uint16_t)helper_last;
    if (p4_package_provider_claim(provider, P4_PACKAGE_CLAIM_COSMETIC)) {
        input_release(&input);
        return refuse_hard(provider, key, file, "cannot claim the selected cosmetic source");
    }
    char helper_text[24];
    if (helper_last == helper_number) snprintf(helper_text, sizeof helper_text, "%u", (unsigned)helper_number);
    else snprintf(helper_text, sizeof helper_text, "%u..%u", (unsigned)helper_number, (unsigned)helper_last);
    fprintf(stderr, "p4pc: resource-effect %s: %s (%u bytes, %u nodes) on %s helper %s\n", key, input.file,
            (unsigned)input.length, p4_effect_node_count(input.epl), input.replaces, helper_text);
    for (size_t i = 0; i < prepared_count; ++i) {
        EffectInput *other = &prepared[i];
        if (!strcmp(other->key, input.key) || !key_compare(other->replaces, input.replaces)) {
            const P4PackageInfo *left = p4_package_provider_info(other->provider);
            fprintf(stderr, "p4pc: resource-effect %s (%s) from provider %s overrides %s (%s) from provider %s\n", input.key,
                    input.replaces, info->id, other->key, other->replaces, left ? left->id : "?");
            input_release(other);
            *other = input; /* catalog order: the later selected package wins */
            return 0;
        }
    }
    if (prepared_count == prepared_capacity) {
        size_t next = prepared_capacity ? prepared_capacity * 2 : 8;
        EffectInput *grown = realloc(prepared, next * sizeof *grown);
        if (!grown) {
            input_release(&input);
            return refuse_hard(provider, key, file, "resource metadata budget exhausted");
        }
        prepared = grown;
        prepared_capacity = next;
    }
    prepared[prepared_count++] = input;
    return 0;
}

static int prepare(void *unused)
{
    (void)unused;
    if (table || prepared_count) return -1;
    for (size_t i = 0, n = p4_packages_count(); i < n; ++i) {
        const P4PackageProvider *provider = p4_packages_provider(i);
        size_t count = 0;
        const P4PackageField *fields = p4_package_provider_fields(provider, &count);
        for (size_t first = 0; first < count;) {
            size_t last = first + 1;
            while (last < count && !strcmp(fields[first].section, fields[last].section) &&
                   !strcmp(fields[first].argument, fields[last].argument))
                ++last;
            if (!strcmp(fields[first].section, "resource-effect")) {
                char reason[192];
                const int gate = p4_mod_setting_section_gate(provider, fields + first, last - first, reason, sizeof reason);
                if (gate < 0) return refuse_hard(provider, fields[first].argument, NULL, reason);
                if (gate && prepare_effect(provider, fields + first, last - first)) {
                    if (hard_refusal) return -1;
                    /* Logged and listed on the mod's MODS menu page (p4_package_warning). */
                    char warning[320];
                    snprintf(warning, sizeof warning, "%.250s: skipped, the rest of the mod loads", soft_message);
                    p4_package_provider_warn(provider, warning);
                }
            }
            first = last;
        }
    }
    return p4_package_boot_provide(prepared_count ? prepared : NULL);
}

static int finalize_prepare(void *unused)
{
    (void)unused;
    for (size_t i = 0; i < prepared_count; ++i) {
        EffectInput *input = &prepared[i];
        for (size_t p = 0; p < input->plan_count; ++p) {
            P4PackageFile *check = NULL;
            if (p4_package_file_plan_open(input->plans[p], &check))
                return refuse_hard(input->provider, input->key, input->file, "selected source changed before publication");
            if (p4_package_file_close(check))
                return refuse_hard(input->provider, input->key, input->file, "selected source failed final identity check");
        }
    }
    return 0;
}

static void rollback(void *unused)
{
    (void)unused;
    prepared_clear(); /* early pass only, before raw file exposure */
}

static int runtime_prepare(void *unused)
{
    (void)unused;
    if (table_active) return p4_package_boot_fail(NULL, "Effect table still active");
    if (!prepared_count) return p4_package_boot_provide(NULL);
    table = calloc(prepared_count, sizeof *table);
    if (!table) return p4_package_boot_fail(NULL, "Cannot publish the selected model effects");
    for (size_t i = 0; i < prepared_count; ++i) {
        EffectInput *input = &prepared[i];
        if (!p4_package_provider_selected(input->provider))
            return p4_package_boot_fail(NULL, "Selected effect provider is no longer active");
        const P4PackageInfo *info = p4_package_provider_info(input->provider);
        EffectEntry *e = &table[table_count++];
        snprintf(e->replaces, sizeof e->replaces, "%s", input->replaces);
        snprintf(e->name, sizeof e->name, "%s", input->key);
        snprintf(e->provider, sizeof e->provider, "%s", info ? info->id : "?");
        e->epl = input->epl;
        e->length = input->length;
        e->flags = input->flags;
        e->first = input->first;
        e->last = input->last;
        input->epl = NULL; /* the table owns it now */
        input->length = 0;
    }
    table_active = table_count != 0;
    return p4_package_boot_provide(table_active ? table : NULL);
}

static const char *const sections[] = {"resource-effect", NULL};
static const char *const dependencies[] = {P4_MOD_SETTINGS_HANDLER, NULL};
const P4PackageHandler p4_resources_effects_boot_provider = {
    .name = P4_RESOURCES_EFFECTS_HANDLER,
    .sections = sections,
    .prepare = prepare,
    .rollback = rollback,
    .boot_phase = P4_PACKAGE_BOOT_RESOURCES,
    .dependencies = dependencies,
    .finalize_prepare = finalize_prepare,
    .runtime_prepare = runtime_prepare
};
