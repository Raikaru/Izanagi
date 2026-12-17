#include "p4pc/mods.h"
#include "p4pc/mod_setting_store.h"
#include "p4pc/mod_lifecycle.h"
#include "p4pc/mod_artifacts.h"
#include "../config/p4cfg.h"
#include "p4pc/hostpath.h"
#include "p4pc/os.h"
#include "p4pc/packages.h"
#include <SDL3/SDL.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *configured_root(char path[1200])
{
    const char *root = p4_host_getenv("P4PC_MOD_DIR");
    if (!root || !root[0]) root = p4cfg_get("mods.directory");
    if (root && root[0]) return root;
    const char *config = p4cfg_path();
    if (!config || strlen(config) >= 1200) {
        fprintf(stderr, "p4pc: mods: configured root needs a settings path or P4PC_MOD_DIR\n");
        return NULL;
    }
    strcpy(path, config);
    char *slash = strrchr(path, '/'), *back = strrchr(path, '\\');
    if (back && (!slash || back > slash)) slash = back;
    size_t base = slash ? (size_t)(slash - path + 1) : 0;
    if (base + sizeof "mods" > 1200) return NULL;
    memcpy(path + base, "mods", sizeof "mods");
    return path;
}
/* Per-mod settings live beside p4pc.ini; without a settings file (P4PC_CONFIG=none)
 * they stay at their declared defaults and writes are refused. */
static void settings_root(void)
{
    const char *config = p4cfg_path();
    char directory[1200];
    if (!config || strlen(config) >= sizeof directory) {
        p4_mod_setting_store_root(NULL);
        p4_mod_lifecycle_root(NULL);
        p4_mod_artifact_root(NULL);
        return;
    }
    strcpy(directory, config);
    char *slash = strrchr(directory, '/'), *back = strrchr(directory, '\\');
    if (back && (!slash || back > slash)) slash = back;
    if (slash) *slash = 0;
    else strcpy(directory, ".");
    if (p4_mod_setting_store_root(directory[0] ? directory : "/"))
        fprintf(stderr, "p4pc: mods: cannot use the settings directory for mod settings\n");
    /* The lifecycle session lives beside them; nothing is written until a mod asks. */
    if (p4_mod_lifecycle_root(directory[0] ? directory : "/"))
        fprintf(stderr, "p4pc: mods: cannot use the settings directory for mod lifecycle records\n");
    /* Mod artifacts (p4.artifacts) too; folders are created on a mod's first write. */
    if (p4_mod_artifact_root(directory[0] ? directory : "/"))
        fprintf(stderr, "p4pc: mods: cannot use the settings directory for mod artifacts\n");
}
/* Mods shipped with the game live, read-only, in the program's own `mods`
 * directory (an installed package's base path); nothing there is enabled until
 * the player selects it. P4PC_BUNDLED_MOD_DIR replaces it (empty: none). */
const char *p4_mods_bundled_root(char path[1200])
{
    const char *override = p4_host_getenv("P4PC_BUNDLED_MOD_DIR");
    if (override) {
        if (!override[0] || strlen(override) >= 1200) return NULL;
        strcpy(path, override);
        return path;
    }
    const char *base = SDL_GetBasePath();
    if (!base || strlen(base) + sizeof "mods" > 1200) return NULL;
    snprintf(path, 1200, "%smods", base);
    return path;
}
int p4_mods_configured_installations_scan(P4PackageInstallationVisitor visitor, void *user)
{
    p4cfg_load();
    settings_root();
    char path[1200], bundled[1200];
    const char *root = configured_root(path);
    if (!root) return -1;
    /* A fresh settings directory need not contain a mods folder. Only the
     * implicit default may be absent; explicit roots must still be valid. */
    const char *env_root = p4_host_getenv("P4PC_MOD_DIR");
    const char *ini_root = p4cfg_get("mods.directory");
    if ((!env_root || !env_root[0]) && (!ini_root || !ini_root[0]) &&
            !p4_os_is_dir_nofollow(root)) {
        char resolved[1200];
        if (p4_os_resolved_path(root, resolved, sizeof resolved) && errno == ENOENT)
            root = NULL;
    }
    return p4_mods_installations_scan_bundled(root, p4_mods_bundled_root(bundled), visitor, user);
}
/* A mod that [require]s a mod shipped with the game must keep working after an update that adds the requirement (hard mode
 * began to require the bundled Freeze and Shock library; a player's p4pc.ini lists only hard mode). Before staging, every
 * enabled mod's requirement that is not enabled but is a valid bundled mod of a satisfying version is enabled too, with
 * the settings the requirement names written the way the MODS hub writes them, and the new list is saved to p4pc.ini
 * (best effort: this run uses it either way). Anything else (not installed, too old, a player copy) is left to admission,
 * which refuses the dependent with its reason. Each automatic enable leaves a notice on the library's MODS page. */
#define AUTO_MAX 64
typedef struct AutoInstall {
    char id[64], name[64], version[32];
    int bundled;
    P4PackageRequirement *requires;
    size_t requireCount;
    P4ModSettingDecl *decls;
    size_t declCount;
} AutoInstall;
typedef struct AutoScan { AutoInstall items[AUTO_MAX]; size_t count; } AutoScan;
static AutoScan *autoScan;
static struct { char id[64], dependent[64]; int moved; } autoNotices[AUTO_MAX];
static size_t autoNoticeCount;
static int auto_collect(const P4PackageInstallation *source, void *user)
{
    AutoScan *scan = user;
    if (!source->info || scan->count == AUTO_MAX) return 0;
    AutoInstall *item = &scan->items[scan->count];
    memset(item, 0, sizeof *item);
    snprintf(item->id, sizeof item->id, "%s", source->info->id);
    snprintf(item->name, sizeof item->name, "%s", source->info->name[0] ? source->info->name : source->info->id);
    snprintf(item->version, sizeof item->version, "%s", source->info->version);
    item->bundled = source->bundled;
    char reason[256];
    P4PackageRequirement *requires = malloc(P4_PACKAGE_REQUIRES_MAX * sizeof *requires);
    if (!requires) return 0;
    if (p4_package_requirements(source->info, source->fields, source->field_count, requires, &item->requireCount,
                                reason, sizeof reason)) item->requireCount = 0;
    if (item->requireCount) item->requires = requires;
    else free(requires);
    if (p4_mod_setting_declarations(source->fields, source->field_count, &item->decls, &item->declCount,
                                    reason, sizeof reason)) { item->decls = NULL; item->declCount = 0; }
    ++scan->count;
    return 0;
}
static const AutoInstall *auto_find(const AutoScan *scan, const char *id)
{
    for (size_t i = 0; i < scan->count; ++i)
        if (!strcmp(scan->items[i].id, id)) return &scan->items[i];
    return NULL;
}
static int auto_listed(char ids[][64], size_t count, const char *id)
{
    for (size_t i = 0; i < count; ++i)
        if (!strcmp(ids[i], id)) return 1;
    return 0;
}
static void auto_free(AutoScan *scan)
{
    for (size_t i = 0; i < scan->count; ++i) {
        free(scan->items[i].requires);
        free(scan->items[i].decls);
    }
    free(scan);
}
/* Settings that moved into a mod of their own. Wild Card Arsenal (p4pc.yu-arsenal) took Yu's weapon classes from Physical Split
 * (its YU USES EVERY WEAPON CLASS setting, on by default beside PHYSICAL SPLIT) and from FES Weapons (which gave him the fans,
 * shields and revolvers). A player whose settings enabled the old mod with the old behaviour on gets the new mod enabled ONCE, so
 * Yu can still equip what he could. `mods.migrated` in the settings file lists the moves that have run: p4_mods_migrations_stamp
 * writes it at the first start after the update even when no mod is enabled, so a player who enables Physical Split later is not
 * given the arsenal (a settings file that does not exist yet cannot be stamped: that player's first session may still be migrated,
 * which only enables a mod that adds a feature). A mod the player disabled after the move stays disabled. Nothing is refused here:
 * a missing, older or player-copied target is simply not enabled. */
typedef struct MovedSetting {
    const char *stamp, *from, *key, *needKey, *needValue, *to;
} MovedSetting;
static const MovedSetting moved[] = {
    /* the old mod is enabled with PHYSICAL SPLIT on and `yu-classes` not turned off */
    {"yu-arsenal", "p4pc.physsplit", "yu-classes", "split", "on", "p4pc.yu-arsenal"},
    /* the old mod is enabled (it had no setting for this) */
    {"yu-arsenal", "p4pc.fes-weapons", NULL, NULL, NULL, "p4pc.yu-arsenal"},
};
static int moved_done(const char *stamp)
{
    const char *list = p4cfg_get("mods.migrated");
    size_t length = strlen(stamp);
    for (const char *p = list ? list : ""; *p;) {
        while (*p == ' ' || *p == '\t' || *p == ',') ++p;
        const char *end = p;
        while (*end && *end != ',' && *end != ' ' && *end != '\t') ++end;
        if ((size_t)(end - p) == length && !memcmp(p, stamp, length)) return 1;
        p = end;
    }
    return 0;
}
static void moved_stamp(const char *stamp)
{
    const char *list = p4cfg_get("mods.migrated");
    char text[256];
    if (moved_done(stamp)) return;
    snprintf(text, sizeof text, "%s%s%s", list && list[0] ? list : "", list && list[0] ? "," : "", stamp);
    if (p4cfg_set_str("mods.migrated", text)) fprintf(stderr, "p4pc: mods: the migration stamp could not be saved to the settings file\n");
}
/* Stamps every move that has not run, without enabling anything: called at a start with no mod enabled. */
void p4_mods_migrations_stamp(void)
{
    for (size_t i = 0; i < sizeof moved / sizeof moved[0]; ++i) moved_stamp(moved[i].stamp);
}
static int moved_applies(const MovedSetting *rule, const AutoInstall *from)
{
    char stored[P4_MOD_SETTING_VALUE_MAX], reason[192];
    if (rule->needKey) {
        int found = p4_mod_setting_stored(from->id, rule->needKey, stored, sizeof stored, reason, sizeof reason);
        if (found <= 0 || strcmp(stored, rule->needValue)) return 0;
    }
    if (rule->key) {
        int found = p4_mod_setting_stored(from->id, rule->key, stored, sizeof stored, reason, sizeof reason);
        if (found > 0 && !strcmp(stored, "off")) return 0; /* absent is the old default, on */
    }
    return 1;
}
/* Returns `enabled`, or `out` holding the extended list (the extended list is also saved as mods.enabled). */
const char *p4_mods_auto_enable_required(const char *root, const char *bundled_root, const char *enabled,
                                        char *out, size_t capacity)
{
    static char ids[AUTO_MAX][64];
    size_t count = 0;
    autoNoticeCount = 0;
    for (const char *p = enabled; *p;) {
        while (*p == ' ' || *p == '\t') ++p;
        const char *end = strchr(p, ',');
        if (!end) end = p + strlen(p);
        const char *trim = end;
        while (trim > p && (trim[-1] == ' ' || trim[-1] == '\t')) --trim;
        if (trim == p || (size_t)(trim - p) >= sizeof ids[0] || count == AUTO_MAX) return enabled;
        memcpy(ids[count], p, (size_t)(trim - p));
        ids[count][trim - p] = 0;
        ++count;
        if (!*end) break;
        p = end + 1;
    }
    AutoScan *scan = calloc(1, sizeof *scan);
    if (!scan) return enabled;
    if (p4_mods_installations_scan_bundled(root, bundled_root, auto_collect, scan)) { auto_free(scan); return enabled; }
    size_t before = count;
    for (size_t m = 0; m < sizeof moved / sizeof moved[0]; ++m) { /* moved settings: once per stamp */
        const MovedSetting *rule = &moved[m];
        if (moved_done(rule->stamp) || !auto_listed(ids, count, rule->from) || auto_listed(ids, count, rule->to)) continue;
        const AutoInstall *from = auto_find(scan, rule->from), *target = auto_find(scan, rule->to);
        if (!from || !target || !target->bundled || count == AUTO_MAX || !moved_applies(rule, from)) continue;
        snprintf(ids[count], sizeof ids[0], "%s", target->id);
        ++count;
        if (autoNoticeCount < AUTO_MAX) {
            snprintf(autoNotices[autoNoticeCount].id, sizeof autoNotices[0].id, "%s", target->id);
            snprintf(autoNotices[autoNoticeCount].dependent, sizeof autoNotices[0].dependent, "%s", from->name);
            autoNotices[autoNoticeCount].moved = 1;
            ++autoNoticeCount;
        }
        fprintf(stderr, "p4pc: mods: enabled %s automatically: it took over a setting of %s\n", target->id, from->id);
    }
    for (size_t m = 0; m < sizeof moved / sizeof moved[0]; ++m) moved_stamp(moved[m].stamp);
    for (size_t i = 0; i < count; ++i) { /* newly listed libraries are checked for their own requirements too */
        const AutoInstall *dependent = auto_find(scan, ids[i]);
        for (size_t r = 0; dependent && r < dependent->requireCount; ++r) {
            const P4PackageRequirement *need = &dependent->requires[r];
            if (need->companion || auto_listed(ids, count, need->id)) continue;
            const AutoInstall *library = auto_find(scan, need->id);
            if (!library || !library->bundled || count == AUTO_MAX ||
                p4_package_version_satisfies(library->version, need->major, need->minor) <= 0) continue;
            for (size_t s = 0; s < need->setting_count; ++s) {
                const P4ModSettingDecl *decl = p4_mod_setting_find(library->decls, library->declCount, need->settings[s].key);
                char stored[P4_MOD_SETTING_VALUE_MAX], reason[192];
                if (!decl) continue;
                int found = p4_mod_setting_stored(library->id, need->settings[s].key, stored, sizeof stored, reason, sizeof reason);
                if (found >= 0 && !strcmp(decl->choices[p4_mod_setting_choice(decl, found > 0 ? stored : NULL)],
                                          need->settings[s].value)) continue;
                if (p4_mod_setting_store(library->id, need->settings[s].key, need->settings[s].value, reason, sizeof reason))
                    fprintf(stderr, "p4pc: mods: cannot write %s setting %s for %s: %s\n", library->id,
                            need->settings[s].key, dependent->name, reason);
            }
            snprintf(ids[count], sizeof ids[0], "%s", library->id);
            ++count;
            if (autoNoticeCount < AUTO_MAX) {
                snprintf(autoNotices[autoNoticeCount].id, sizeof autoNotices[0].id, "%s", library->id);
                snprintf(autoNotices[autoNoticeCount].dependent, sizeof autoNotices[0].dependent, "%s", dependent->name);
                autoNotices[autoNoticeCount].moved = 0;
                ++autoNoticeCount;
            }
            fprintf(stderr, "p4pc: mods: enabled %s automatically: %s requires it\n", library->id, dependent->id);
        }
    }
    auto_free(scan);
    if (count == before) return enabled;
    size_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        int n = snprintf(out + used, capacity - used, "%s%s", i ? "," : "", ids[i]);
        if (n < 0 || (size_t)n >= capacity - used) { autoNoticeCount = 0; return enabled; }
        used += (size_t)n;
    }
    if (p4cfg_set_str("mods.enabled", out))
        fprintf(stderr, "p4pc: mods: the automatic enable could not be saved to the settings file\n");
    return out;
}
void p4_mods_auto_notices_record(void)
{
    for (size_t i = 0; i < autoNoticeCount; ++i) {
        char text[160];
        if (autoNotices[i].moved)
            snprintf(text, sizeof text, "Enabled automatically: this used to be part of %s.", autoNotices[i].dependent);
        else
            snprintf(text, sizeof text, "Enabled automatically because %s requires it.", autoNotices[i].dependent);
        p4_package_warning_record(P4_PACKAGE_MOD, autoNotices[i].id, text);
    }
    autoNoticeCount = 0;
}
int p4_mods_init(void)
{
    if (p4_mod_witness_validate()) return -1;
    const char *switch_value = getenv("P4PC_MODS");
    if (switch_value && !strcmp(switch_value, "0")) {
        int rc = p4_mods_stage(NULL, NULL);
        p4_mods_assert_disabled();
        return rc;
    }
    if (switch_value && strcmp(switch_value, "1")) {
        fprintf(stderr, "p4pc: mods: P4PC_MODS must be 0 or 1\n");
        return -1;
    }
    p4cfg_load();
    const char *enabled = p4cfg_get("mods.enabled");
    if (!enabled || !enabled[0]) {
        p4_mods_migrations_stamp();
        return p4_mods_stage(NULL, NULL);
    }
    /* Ordinary automation never consumes player settings. Only the explicitly
     * labelled, non-fidelity mod-test lane may exercise the real player loader. */
    if (!p4_mod_witness_enabled() && p4_packages_automation_requested()) {
        fprintf(stderr, "p4pc: mods: automation requires P4PC_MODS=0\n");
        return -1;
    }
    settings_root();
    char path[1200], bundled[1200];
    const char *root = configured_root(path);
    if (!root) return -1;
    char expanded[4096];
    const char *bundledRoot = p4_mods_bundled_root(bundled);
    enabled = p4_mods_auto_enable_required(root, bundledRoot, enabled, expanded, sizeof expanded);
    if (p4_mods_stage_bundled(root, bundledRoot, enabled)) return -1;
    p4_mods_auto_notices_record();
    const char *order = p4cfg_get("mods.load_order");
    if (order && order[0] && p4_mods_set_load_order(order)) {
        fprintf(stderr, "p4pc: mods: invalid load_order selector\n");
        return -1;
    }
    return 0;
}
