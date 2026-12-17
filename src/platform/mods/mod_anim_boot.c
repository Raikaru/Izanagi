/* [resource-animation owner:key]: a party member borrows another character's animation set for a class of weapons
 * (docs/modding/animations.md). Same admission pattern as resource-model (mod_models_boot.c): bounded lowercase owner:key,
 * explicit nonzero revision, a semantic claim, refusals that name the declaration, later selected package wins an
 * overlapping unit and item. Early CPU preparation reads the donor from the player's disc (or Golden install), cooks the
 * kit (or loads its cached cook) and keeps it; the runtime phase freezes the kit table the model hooks consult
 * (src/platform/models/p4model_kit_rt.c). A donor the player does not have (no Golden configured) is not a refusal: the
 * declaration is skipped, the log says why, and the character keeps their own animations. */
#include "p4pc/mod_anim_kit.h"
#include "p4pc/content_digest.h"
#include "p4pc/golden_source.h"
#include "p4pc/hostpath.h"
#include "p4pc/mod_setting_gate.h"
#include "p4pc/os.h"
#include "p4pc/vfs_source.h"
#include "../config/p4cfg.h"
#include "../models/p4model_donor.h"
#include "../models/p4model_retarget.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KIT_RANGES_MAX 32
#define SOURCE_BYTES_MAX (96u << 20)

typedef struct Range {
    uint32_t first, last;
} Range;

struct P4AnimKit {
    char key[96], provider[64];
    uint32_t unit;
    Range items[KIT_RANGES_MAX];
    uint32_t item_ranges;
    uint8_t *blob;
    size_t size;
    int cache_hit;
    const P4PackageProvider *package;
};

int p4_anim_kits_on;
static P4AnimKit *prepared;
static size_t prepared_count, prepared_capacity;
static P4AnimKit *table;
static size_t table_count;

/* ------------------------------------------------------------------------------------------------
 * Table */

const P4AnimKit *p4_anim_kit_for(uint32_t unit, uint32_t item)
{
    if (!p4_anim_kits_on) return NULL;
    const P4AnimKit *found = NULL;
    for (size_t i = 0; i < table_count; ++i) { /* catalog order: the later selected package wins */
        if (table[i].unit != unit) continue;
        for (uint32_t r = 0; r < table[i].item_ranges; ++r)
            if (item >= table[i].items[r].first && item <= table[i].items[r].last) found = &table[i];
    }
    return found;
}

const uint8_t *p4_anim_kit_blob(const P4AnimKit *kit, size_t *size)
{
    if (size) *size = kit ? kit->size : 0;
    return kit ? kit->blob : NULL;
}

const char *p4_anim_kit_name(const P4AnimKit *kit)
{
    return kit ? kit->key : "";
}

uint32_t p4_anim_kit_count(void)
{
    return (uint32_t)table_count;
}

int p4_anim_kits_unit(uint32_t unit)
{
    for (size_t i = 0; p4_anim_kits_on && i < table_count; ++i)
        if (table[i].unit == unit) return 1;
    return 0;
}

static void kit_release(P4AnimKit *kit)
{
    free(kit->blob);
    memset(kit, 0, sizeof *kit);
}

void p4_anim_kits_table_clear(void)
{
    for (size_t i = 0; i < table_count; ++i) kit_release(&table[i]);
    free(table);
    table = NULL;
    table_count = 0;
    p4_anim_kits_on = 0;
}

static void prepared_clear(void)
{
    for (size_t i = 0; i < prepared_count; ++i) kit_release(&prepared[i]);
    free(prepared);
    prepared = NULL;
    prepared_count = prepared_capacity = 0;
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

static int qualified(const char *key)
{
    if (!key) return 0;
    const char *colon = strchr(key, ':');
    if (!colon || colon == key || !colon[1] || strchr(colon + 1, ':')) return 0;
    size_t owner = (size_t)(colon - key), total = strlen(key);
    return owner < 64 && total < 96 && identifier(key, owner) && identifier(colon + 1, total - owner - 1);
}

static int decimal(const char *text, uint32_t *out, int allow_zero)
{
    if (!text || !*text) return 0;
    uint32_t value = 0;
    do {
        unsigned char c = (unsigned char)*text++;
        if (c < '0' || c > '9' || value > (UINT32_MAX - (c - '0')) / 10u) return 0;
        value = value * 10u + c - '0';
    } while (*text);
    if (!value && !allow_zero) return 0;
    *out = value;
    return 1;
}

/* "77-111,150": ranges of item ids */
static int parse_items(const char *text, Range *out, uint32_t *count)
{
    char copy[256];
    if (!text || strlen(text) >= sizeof copy) return 0;
    snprintf(copy, sizeof copy, "%s", text);
    *count = 0;
    for (char *token = strtok(copy, ","); token; token = strtok(NULL, ",")) {
        while (*token == ' ') ++token;
        char *dash = strchr(token, '-');
        uint32_t a, b;
        if (dash) *dash = 0;
        if (!decimal(token, &a, 1) || (dash && !decimal(dash + 1, &b, 1))) return 0;
        if (!dash) b = a;
        if (b < a || b > 0xFFFFu || *count >= KIT_RANGES_MAX) return 0;
        out[(*count)++] = (Range){a, b};
    }
    return *count != 0;
}

/* p4_anim_kit_probe runs prepare_kit's availability checks (the inputs readable, the donor row present) without cooking, refusing
 * or logging: data.luau asks it while the tables build, before the resources phase cooks the kits. */
static int probing, probe_available;
static int refuse(const P4PackageProvider *provider, const char *key, const char *why)
{
    if (probing) return -1;
    char message[640];
    snprintf(message, sizeof message, "resource-animation %.95s: %.480s", key ? key : "?", why);
    p4_package_provider_refuse(provider, message);
    return -1;
}

/* ------------------------------------------------------------------------------------------------
 * Sources: disc:<key>[#member] (the disc, else the developer tree) and golden:<key>[#member] (the configured Golden install). */

typedef struct Source {
    uint8_t *storage;        /* the whole file */
    const uint8_t *bytes;    /* the pack member, or the file */
    size_t size;
} Source;

static void source_free(Source *s)
{
    free(s->storage);
    memset(s, 0, sizeof *s);
}

static int member_of(Source *s, size_t total, const char *member, int golden, char *why, size_t cap)
{
    if (!member) {
        s->bytes = s->storage;
        s->size = total;
        return 0;
    }
    int found = golden ? p4_golden_pak2_find(s->storage, total, member, &s->bytes, &s->size) : 1;
    if (found > 0) found = golden ? p4_golden_bin_find(s->storage, total, member, &s->bytes, &s->size) : p4_pack_member(s->storage, total, member, &s->bytes, &s->size);
    if (found) {
        snprintf(why, cap, "the pack has no member %s", member);
        return -1;
    }
    return 0;
}

static const char *golden_directory(char *out, size_t cap)
{
    p4cfg_load();
    const char *configured = p4cfg_get("golden.install");
    if (!configured || !*configured) {
        const char *env = p4_host_getenv("P4PC_GOLDEN");
        configured = env && *env ? env : NULL;
    }
    if (!configured || p4_golden_locate(configured, out, cap)) return NULL;
    return out;
}

/* 0 read; 1 not available (reason in why: the player does not have it); -1 unreadable or malformed. */
static int source_read(const char *spec, Source *out, char *why, size_t cap)
{
    memset(out, 0, sizeof *out);
    char path[256], member[128] = "";
    int golden = !strncmp(spec, "golden:", 7);
    if (!golden && strncmp(spec, "disc:", 5)) {
        snprintf(why, cap, "%s must start with disc: or golden:", spec);
        return -1;
    }
    const char *rest = spec + (golden ? 7 : 5), *hash = strchr(rest, '#');
    size_t length = hash ? (size_t)(hash - rest) : strlen(rest);
    if (!length || length >= sizeof path || (hash && (!hash[1] || strlen(hash + 1) >= sizeof member))) {
        snprintf(why, cap, "%s names no file or an over-long one", spec);
        return -1;
    }
    memcpy(path, rest, length);
    path[length] = 0;
    if (hash) snprintf(member, sizeof member, "%s", hash + 1);
    size_t total = 0;
    if (golden) {
        char directory[1100], cpk_path[1200], reason[160] = "";
        if (!golden_directory(directory, sizeof directory)) {
            snprintf(why, cap, "no Golden install is configured (golden.install)");
            return 1;
        }
        snprintf(cpk_path, sizeof cpk_path, "%s/data.cpk", directory);
        P4GoldenCpk cpk;
        P4GoldenCpkEntry entry;
        if (p4_golden_cpk_open(&cpk, cpk_path, reason, sizeof reason)) {
            snprintf(why, cap, "the Golden install cannot be read (%s)", reason);
            return 1;
        }
        int found = p4_golden_cpk_find(&cpk, path, &entry);
        if (found || p4_golden_cpk_read(&cpk, &entry, &out->storage, &total, reason, sizeof reason)) {
            p4_golden_cpk_close(&cpk);
            snprintf(why, cap, "%s is not in the Golden install", path);
            return found > 0 ? 1 : -1;
        }
        p4_golden_cpk_close(&cpk);
    } else {
        P4VfsSourcePlan *plan = NULL;
        int found = vfs_source_plan_acquire(P4_VFS_DISC, path, &plan);
        if (found > 0) found = vfs_source_plan_acquire(P4_VFS_DEVELOPER, path, &plan);
        if (found) {
            snprintf(why, cap, "%s is not on the disc", path);
            return found > 0 ? 1 : -1;
        }
        const P4VfsSourceInfo *info = vfs_source_plan_info(plan);
        if (!info->size || info->size > SOURCE_BYTES_MAX || !(out->storage = malloc((size_t)info->size)) ||
            vfs_source_plan_read_at(plan, 0, out->storage, (size_t)info->size)) {
            vfs_source_plan_release(plan);
            source_free(out);
            snprintf(why, cap, "%s cannot be read", path);
            return -1;
        }
        total = (size_t)info->size;
        vfs_source_plan_release(plan);
    }
    if (member_of(out, total, hash ? member : NULL, golden, why, cap)) {
        source_free(out);
        return -1;
    }
    return 0;
}

/* One row of the donor's MODEL.TBL: a party row (332 bytes on the disc, 382 in Golden's table) from the 4-byte header. */
static int row_read(int golden, uint32_t row, uint8_t *out, size_t out_size, char *why, size_t cap)
{
    Source table_source;
    const size_t stride = golden ? 382 : 332;
    if (golden) {
        char directory[1100], cpk_path[1200], reason[160] = "";
        if (!golden_directory(directory, sizeof directory)) {
            snprintf(why, cap, "no Golden install is configured (golden.install)");
            return 1;
        }
        snprintf(cpk_path, sizeof cpk_path, "%s/data_e.cpk", directory);
        P4GoldenCpk cpk;
        P4GoldenCpkEntry entry;
        size_t total = 0;
        memset(&table_source, 0, sizeof table_source);
        uint8_t *bin = NULL;
        if (p4_golden_cpk_open(&cpk, cpk_path, reason, sizeof reason)) {
            snprintf(why, cap, "the Golden install cannot be read (%s)", reason);
            return 1;
        }
        int bad = p4_golden_cpk_find(&cpk, "init_free.bin", &entry) || p4_golden_cpk_read(&cpk, &entry, &bin, &total, reason, sizeof reason);
        p4_golden_cpk_close(&cpk);
        const uint8_t *tbl;
        size_t ts;
        if (bad || p4_golden_bin_find(bin, total, "battle/MODEL.TBL", &tbl, &ts) || ts < 4 + (size_t)(row + 1) * stride) {
            free(bin);
            snprintf(why, cap, "Golden's battle/MODEL.TBL has no row %u", (unsigned)row);
            return 1;
        }
        memcpy(out, tbl + 4 + (size_t)row * stride, out_size);
        free(bin);
        return 0;
    }
    int r = source_read("disc:BTL/BATTLE/MODEL.TBL", &table_source, why, cap);
    if (r) return r;
    if (table_source.size < 4 + (size_t)(row + 1) * stride) {
        source_free(&table_source);
        snprintf(why, cap, "the disc's battle/MODEL.TBL has no row %u", (unsigned)row);
        return -1;
    }
    memcpy(out, table_source.bytes + 4 + (size_t)row * stride, out_size);
    source_free(&table_source);
    return 0;
}

static const char *cache_directory(char out[1200])
{
    const char *env = p4_host_getenv("P4PC_MODEL_CACHE");
    if (env && env[0]) {
        if (!strcmp(env, "none") || strlen(env) >= 1200) return NULL;
        strcpy(out, env);
        return out;
    }
    const char *config = p4cfg_path();
    if (!config || strlen(config) + sizeof "/model-cache" >= 1200) return NULL;
    strcpy(out, config);
    char *slash = strrchr(out, '/'), *back = strrchr(out, '\\');
    if (back && (!slash || back > slash)) slash = back;
    if (slash) strcpy(slash, "/model-cache");
    else strcpy(out, "model-cache");
    return out;
}

static void hash_part(P4ContentDigest *d, const char *tag, const void *bytes, size_t size)
{
    uint64_t n = size;
    p4_content_digest_update(d, tag, strlen(tag) + 1);
    p4_content_digest_update(d, &n, sizeof n);
    if (size) p4_content_digest_update(d, bytes, size);
}

static int prepare_kit(const P4PackageProvider *provider, const P4PackageField *fields, size_t count)
{
    const char *key = fields[0].argument, *schema = NULL, *revision = NULL, *unit_text = NULL, *host_spec = NULL,
               *donor_spec = NULL, *row_text = NULL, *reference_spec = NULL, *grip_spec = NULL, *items_text = NULL;
    size_t gates = 0;
    if (!p4_package_provider_info(provider) || !p4_package_provider_selected(provider) || !qualified(key))
        return refuse(provider, key, "expected a bounded lowercase owner:key");
    for (size_t i = 0; i < count; ++i) {
        const char *k = fields[i].key, *v = fields[i].value;
        if (!strcmp(k, "schema")) schema = v;
        else if (!strcmp(k, "revision")) revision = v;
        else if (!strcmp(k, "unit")) unit_text = v;
        else if (!strcmp(k, "host")) host_spec = v;
        else if (!strcmp(k, "donor")) donor_spec = v;
        else if (!strcmp(k, "donor.row")) row_text = v;
        else if (!strcmp(k, "donor.reference")) reference_spec = v;
        else if (!strcmp(k, "grip")) grip_spec = v;
        else if (!strcmp(k, "items")) items_text = v;
        else if (!strcmp(k, P4_MOD_SETTING_GATE_FIELD)) ++gates;
        else return refuse(provider, key, "unknown declaration field");
    }
    uint32_t schema_number, revision_number, unit, row;
    P4AnimKit kit;
    memset(&kit, 0, sizeof kit);
    if (gates > 1 || !decimal(schema, &schema_number, 0) || schema_number != 1 || !decimal(revision, &revision_number, 0) ||
        !decimal(unit_text, &unit, 0) || unit > 10 || !host_spec || !donor_spec || !decimal(row_text, &row, 1) || row > 1000 ||
        !parse_items(items_text, kit.items, &kit.item_ranges))
        return refuse(provider, key, "requires schema=1, nonzero revision, unit (1-10), host, donor, donor.row and items (N, A-B, ...)");
    const int golden = !strncmp(donor_spec, "golden:", 7);
    if (golden && (!reference_spec || !grip_spec || strncmp(reference_spec, "golden:", 7) || strncmp(grip_spec, "disc:", 5)))
        return refuse(provider, key, "a golden: donor requires donor.reference=golden:<the host character's Golden model> and grip=disc:<a PS2 model with the weapon attach entry>");
    if (!golden && (reference_spec || (grip_spec && strncmp(grip_spec, "disc:", 5))))
        return refuse(provider, key, "donor.reference belongs to a golden: donor; a disc: donor's grip is its own attach entry");
    if (strncmp(host_spec, "disc:", 5) || (!golden && strncmp(donor_spec, "disc:", 5)))
        return refuse(provider, key, "host and a disc donor must be disc:<pack>#<member>");

    Source host = {0}, donor = {0}, reference = {0}, grip = {0};
    uint8_t row_bytes[382];
    char why[300] = "", error[512] = "";
    int result = -1, status;
    snprintf(kit.key, sizeof kit.key, "%s", key);
    kit.unit = unit;
    kit.package = provider;
    const P4PackageInfo *info = p4_package_provider_info(provider);
    snprintf(kit.provider, sizeof kit.provider, "%s", info->id);
    if ((status = source_read(host_spec, &host, why, sizeof why)) != 0) {
        if (status < 0) return refuse(provider, key, why);
        goto unavailable;
    }
    if ((status = source_read(donor_spec, &donor, why, sizeof why)) != 0) {
        if (status < 0) {
            source_free(&host);
            return refuse(provider, key, why);
        }
        goto unavailable;
    }
    if (golden && ((status = source_read(reference_spec, &reference, why, sizeof why)) != 0 ||
                   (status = source_read(grip_spec, &grip, why, sizeof why)) != 0))
        goto unavailable;
    if ((status = row_read(golden, row, row_bytes, golden ? 382 : 332, why, sizeof why)) != 0) goto unavailable;
    if (probing) {
        probe_available = 1;
        result = 0;
        goto done;
    }
    /* The identity of the cook: the cooker and every input byte */
    char hex[P4_CONTENT_DIGEST_HEX + 1], cache_dir[1200];
    P4ContentDigest digest;
    p4_content_digest_begin(&digest);
    hash_part(&digest, P4_KIT_COOKER_ID, NULL, 0);
    hash_part(&digest, "unit", &unit, sizeof unit);
    hash_part(&digest, "host", host.bytes, host.size);
    hash_part(&digest, "donor", donor.bytes, donor.size);
    hash_part(&digest, "reference", reference.bytes, reference.size);
    hash_part(&digest, "grip", grip.bytes, grip.size);
    hash_part(&digest, "row", row_bytes, golden ? 382 : 332);
    p4_content_digest_end(&digest, hex);
    const char *cache = cache_directory(cache_dir);
    if (cache && p4_kit_cache_load(cache, hex, &kit.blob, &kit.size) == 0) {
        kit.cache_hit = 1;
    } else {
        uint8_t row_cooked[P4_KIT_ROW_BYTES];
        memcpy(row_cooked, row_bytes + P4_KIT_ROW_FIRST, sizeof row_cooked);
        int failed;
        if (golden) {
            P4KitGoldenDonor in;
            memset(&in, 0, sizeof in);
            in.host = host.bytes; in.hostSize = host.size;
            in.goldenHost = reference.bytes; in.goldenHostSize = reference.size;
            in.donor = donor.bytes; in.donorSize = donor.size;
            in.gripRmd = grip.bytes; in.gripRmdSize = grip.size;
            in.row = row_bytes;
            in.unit = unit;
            in.source = hex;
            failed = p4_kit_cook_golden_donor(&in, &kit.blob, &kit.size, error, sizeof error);
        } else {
            P4KitRmdDonor in;
            memset(&in, 0, sizeof in);
            in.host = host.bytes; in.hostSize = host.size;
            in.donor = donor.bytes; in.donorSize = donor.size;
            in.row = row_cooked;
            in.hasKind = 1; /* Yu's Attack hits and sounds like the class owner's (btlActionGetEffectIndices) and keeps its range */
            in.kind = (uint32_t)row_bytes[0x14A] | (uint32_t)row_bytes[0x14B] << 8;
            in.unit = unit;
            in.source = hex;
            in.grip = 1;
            in.gripDummy = P4_KIT_GRIP_DUMMY;
            failed = p4_kit_cook_rmd_donor(&in, &kit.blob, &kit.size, error, sizeof error);
        }
        if (failed) {
            snprintf(why, sizeof why, "cannot retarget the donor: %s", error);
            goto unavailable;
        }
        if (cache && p4_kit_cache_store(cache, kit.blob, kit.size))
            fprintf(stderr, "p4pc: resource-animation %s: cannot write the model cache in %s\n", key, cache);
    }
    if (p4_package_provider_claim(provider, P4_PACKAGE_CLAIM_SEMANTIC)) {
        kit_release(&kit);
        result = refuse(provider, key, "cannot claim the selected gameplay source");
        goto done;
    }
    fprintf(stderr, "p4pc: resource-animation %s: %s animations for unit %u (%u slot animations, items %u-%u%s, %s)\n", key,
            golden ? "Golden's" : "the disc's", (unsigned)unit, (unsigned)p4_kit_header(kit.blob)->animations,
            (unsigned)kit.items[0].first, (unsigned)kit.items[0].last, kit.item_ranges > 1 ? "...": "",
            kit.cache_hit ? "cached cook" : "cooked");
    for (size_t i = 0; i < prepared_count; ++i) {
        if (!strcmp(prepared[i].key, kit.key)) {
            fprintf(stderr, "p4pc: resource-animation %s from provider %s overrides the same key of provider %s\n", key, kit.provider, prepared[i].provider);
            kit_release(&prepared[i]);
            prepared[i] = kit;
            result = 0;
            goto done;
        }
    }
    if (prepared_count == prepared_capacity) {
        size_t next = prepared_capacity ? prepared_capacity * 2 : 4;
        P4AnimKit *grown = realloc(prepared, next * sizeof *grown);
        if (!grown) {
            kit_release(&kit);
            result = refuse(provider, key, "resource metadata budget exhausted");
            goto done;
        }
        prepared = grown;
        prepared_capacity = next;
    }
    prepared[prepared_count++] = kit;
    result = 0;
    goto done;
unavailable:
    /* Not a refusal: the player lacks the donor (or it cannot drive the host); the character keeps their own animations. */
    kit_release(&kit);
    if (!probing)
        fprintf(stderr, "p4pc: resource-animation %s: unavailable (%s); the character keeps their own animations\n", key, why);
    result = 0;
done:
    source_free(&host);
    source_free(&donor);
    source_free(&reference);
    source_free(&grip);
    return result;
}

/* Whether the declaration `key` (owner:name, a selected mod's [resource-animation]) can be cooked from the inputs this player has: the
 * answer data.luau's p4.data.kit gives while the tables build (a malformed or gated-off declaration is "no"; its refusal comes
 * with the resources phase). Answers are kept for the process. */
int p4_anim_kit_probe(const char *key)
{
    static struct { char key[128]; int available; } known[16];
    static size_t known_count;
    if (!key || !key[0] || strlen(key) >= sizeof known[0].key) return 0;
    for (size_t i = 0; i < known_count; ++i)
        if (!strcmp(known[i].key, key)) return known[i].available;
    int available = 0;
    for (size_t i = 0, n = p4_packages_count(); i < n && !available; ++i) {
        const P4PackageProvider *provider = p4_packages_provider(i);
        size_t count = 0;
        const P4PackageField *fields = p4_package_provider_fields(provider, &count);
        for (size_t first = 0; first < count;) {
            size_t last = first + 1;
            while (last < count && !strcmp(fields[first].section, fields[last].section) &&
                   !strcmp(fields[first].argument, fields[last].argument))
                ++last;
            if (!strcmp(fields[first].section, "resource-animation") && !strcmp(fields[first].argument, key)) {
                char reason[192];
                if (p4_mod_setting_section_gate(provider, fields + first, last - first, reason, sizeof reason) > 0) {
                    probing = 1;
                    probe_available = 0;
                    (void)prepare_kit(provider, fields + first, last - first);
                    probing = 0;
                    available = probe_available;
                }
            }
            first = last;
        }
    }
    if (known_count < sizeof known / sizeof known[0]) {
        snprintf(known[known_count].key, sizeof known[0].key, "%s", key);
        known[known_count++].available = available;
    }
    return available;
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
            if (!strcmp(fields[first].section, "resource-animation")) {
                char reason[192];
                const int gate = p4_mod_setting_section_gate(provider, fields + first, last - first, reason, sizeof reason);
                if (gate < 0) return refuse(provider, fields[first].argument, reason);
                if (gate && prepare_kit(provider, fields + first, last - first)) return -1;
            }
            first = last;
        }
    }
    return p4_package_boot_provide(prepared_count ? prepared : NULL);
}

static void rollback(void *unused)
{
    (void)unused;
    prepared_clear(); /* early pass only, before raw file exposure */
}

static int runtime_prepare(void *unused)
{
    (void)unused;
    if (p4_anim_kits_on) return p4_package_boot_fail(NULL, "Animation kit table still active");
    if (!prepared_count) return p4_package_boot_provide(NULL);
    table = prepared;
    table_count = prepared_count;
    prepared = NULL;
    prepared_count = prepared_capacity = 0;
    p4_anim_kits_on = 1;
    return p4_package_boot_provide(table);
}

static const char *const sections[] = {"resource-animation", NULL};
static const char *const dependencies[] = {P4_MOD_SETTINGS_HANDLER, NULL};
const P4PackageHandler p4_resources_animations_boot_provider = {
    .name = P4_RESOURCES_ANIMATIONS_HANDLER,
    .sections = sections,
    .prepare = prepare,
    .rollback = rollback,
    .boot_phase = P4_PACKAGE_BOOT_RESOURCES,
    .dependencies = dependencies,
    .runtime_prepare = runtime_prepare
};
