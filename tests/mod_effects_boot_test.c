/* [resource-effect] boot handler (src/platform/mods/mod_effects_boot.c) on real selected provider plans, the real
 * validator/patcher and the frozen effect table. A developer tree (P4PC_OVERRIDE_DIR) stands in for the disc, so no
 * retail bytes are needed; tests/mod_effects_boot_test.py writes the synthetic packages and models.
 *
 *   mod_effects_boot <mode> <packages root> <enabled ids> <target key>
 *
 * A declaration that cannot be applied is skipped (publish 0, "effect none", the reason on stderr); only a refusal of the package
 * itself makes publish nonzero.
 * Prints "publish <rc>", "warnings <n>" and "warning <i> <text>" lines, then for a published admission "runtime <rc>", "active <0|1>" and
 * "effect <key> <name> <provider> <length> first <n> last <n> flags <n> node0 <colour0 hex> <colour1 hex> tex <n> life <n>
 * node1 tex <n>" or "effect none". */
#include "p4pc/mod_effects.h"
#include "p4pc/mod_setting_store.h"
#include "p4pc/os.h"
#include "p4pc/packages.h"
#include "package_boot_internal.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned u32(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: mod_effects_boot <mode> <root> <enabled> <key>\n");
        return 2;
    }
    const char *mode = argv[1];
    p4_os_setenv("P4PC_CONFIG", "none", 1);
    p4_os_setenv("P4PC_MODS", "0", 1);
    p4_os_setenv("P4PC_PACKS", "0", 1);
    assert(!p4_package_handler_register(&p4_mod_settings_boot_provider)); /* resource-effect `when` */
    assert(!p4_package_handler_register(&p4_resources_effects_boot_provider));
    /* The retail path's only cost: with nothing declared the table is inactive before and after. */
    assert(!p4_model_effects_active() && !p4_model_effect_find(argv[4], NULL, NULL, NULL, NULL, NULL, NULL, NULL));
    P4PackageClient client = {.diagnostic_name = "effect boot fixture", .manifest_name = "mod.ini",
        .section = "[mod]", .kind = P4_PACKAGE_MOD, .mount_files = 1};
    P4PackageRegistry *registry = NULL;
    assert(!p4_package_registry_load(&registry, &client, argv[2], argv[3]));
    int result = p4_package_registry_publish();
    printf("publish %d\n", result);
    /* Non-fatal findings the MODS menu lists on the package's page. */
    printf("warnings %u\n", (unsigned)p4_package_warning_count(P4_PACKAGE_MOD, "boot.a"));
    for (size_t i = 0; p4_package_warning(P4_PACKAGE_MOD, "boot.a", i); ++i)
        printf("warning %u %s\n", (unsigned)i, p4_package_warning(P4_PACKAGE_MOD, "boot.a", i));
    if (result) {
        assert(!p4_model_effects_active());
        fflush(stdout);
        return 0;
    }
    const P4PackageProvider *failed = NULL;
    const char *reason = NULL;
    result = p4_package_registry_runtime_materialize(&failed, &reason);
    printf("runtime %d %s\n", result, reason ? reason : "");
    printf("active %d\n", p4_model_effects_active());
    const uint8_t *bytes = NULL;
    uint32_t length = 0, flags = 0;
    uint16_t first = 0, last = 0;
    const char *name = NULL, *provider = NULL;
    if (p4_model_effect_find(argv[4], &bytes, &length, &first, &last, &flags, &name, &provider)) {
        assert(bytes && length >= 0x470);
        printf("effect %s %s %s %u first %u last %u flags %u node0 %02X%02X%02X %02X%02X%02X tex %u life %u node1 tex %u\n",
               argv[4], name, provider, (unsigned)length, (unsigned)first, (unsigned)last, (unsigned)flags,
               bytes[0x210 + 0x2C + 0x30], bytes[0x210 + 0x2C + 0x31], bytes[0x210 + 0x2C + 0x32],
               bytes[0x210 + 0x2C + 0x34], bytes[0x210 + 0x2C + 0x35], bytes[0x210 + 0x2C + 0x36],
               u32(bytes + 0x210 + 0x120), u32(bytes + 0x210 + 0x2C + 0xB8), u32(bytes + 0x340 + 0x120));
        /* Keys are case-insensitive, as VFS keys are. */
        char lower[256];
        snprintf(lower, sizeof lower, "%s", argv[4]);
        for (char *p = lower; *p; ++p)
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
        assert(p4_model_effect_find(lower, NULL, NULL, NULL, NULL, NULL, NULL, NULL));
    } else {
        printf("effect none\n");
    }
    if (!strcmp(mode, "empty")) assert(!p4_model_effects_active());
    p4_model_effects_session_end();
    assert(!p4_model_effects_active());
    p4_package_registry_retire();
    fflush(stdout);
    return 0;
}
