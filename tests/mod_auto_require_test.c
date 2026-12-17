/* A mod that requires a bundled mod which is not enabled gets it enabled automatically (mods_config.c): the real
 * configuration frontend and package scanner, no payload or VM. argv[1] = settings directory holding fixture.ini. */
#include "p4pc/mods.h"
#include "p4pc/mod_setting_store.h"
#include "../src/platform/config/p4cfg.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "auto_require line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    const char *directory = argv[1], *scenario = argv[2], *expected = argv[3]; /* expected: the enabled list, or "same" */
    char player[1200], bundled[1200], out[4096];
    snprintf(player, sizeof player, "%s/mods", directory);
    snprintf(bundled, sizeof bundled, "%s/bundled", directory);
    p4cfg_load();
    CHECK(!p4_mod_setting_store_root(directory));
    if (!strcmp(scenario, "stamp")) { /* a start with no mod enabled stamps the moves, enables nothing */
        p4_mods_migrations_stamp();
        CHECK(p4cfg_get("mods.migrated") && !strcmp(p4cfg_get("mods.migrated"), "yu-arsenal"));
        p4_mods_migrations_stamp(); /* idempotent */
        CHECK(!strcmp(p4cfg_get("mods.migrated"), "yu-arsenal"));
        printf("auto_require: PASS stamp\n");
        return 0;
    }
    const char *enabled = p4cfg_get("mods.enabled");
    CHECK(enabled && enabled[0]);
    if (!strncmp(scenario, "moved", 5)) { /* a setting that moved into a mod of its own (mods_config.c `moved`) */
        const char *result = p4_mods_auto_enable_required(player, bundled, enabled, out, sizeof out);
        const int same = !strcmp(expected, "same");
        CHECK(same ? result == enabled : !strcmp(result, expected));
        CHECK(same || !strcmp(p4cfg_get("mods.enabled"), expected)); /* saved */
        CHECK(p4cfg_get("mods.migrated") && strstr(p4cfg_get("mods.migrated"), "yu-arsenal")); /* stamped either way */
        p4_mods_auto_notices_record();
        CHECK(p4_package_warning_count(P4_PACKAGE_MOD, "p4pc.yu-arsenal") == (same ? 0u : 1u));
        if (!same) CHECK(strstr(p4_package_warning(P4_PACKAGE_MOD, "p4pc.yu-arsenal", 0), "used to be part of"));
        printf("auto_require: PASS %s %s\n", scenario, same ? "unchanged" : result);
        return 0;
    }
    const char *got = p4_mods_auto_enable_required(player, bundled, enabled, out, sizeof out);
    if (!strcmp(expected, "same")) {
        CHECK(got == enabled && !strcmp(p4cfg_get("mods.enabled"), enabled));
        CHECK(p4_package_warning_count(P4_PACKAGE_MOD, "lib.base") == 0);
        printf("auto_require: PASS %s unchanged\n", scenario);
        return 0;
    }
    CHECK(!strcmp(got, expected));
    CHECK(!strcmp(p4cfg_get("mods.enabled"), expected)); /* saved */
    char stored[64], reason[128];
    CHECK(p4_mod_setting_stored("lib.base", "riders", stored, sizeof stored, reason, sizeof reason) == 1 && !strcmp(stored, "on"));
    p4_mods_auto_notices_record();
    CHECK(p4_package_warning_count(P4_PACKAGE_MOD, "lib.base") == 1);
    CHECK(strstr(p4_package_warning(P4_PACKAGE_MOD, "lib.base", 0), "Enabled automatically because Dependent requires it."));
    printf("auto_require: PASS %s enabled=%s\n", scenario, got);
    return 0;
}
