/* [resource-animation] boot handler (src/platform/mods/mod_anim_boot.c) on real selected provider plans, the real retarget and the
 * frozen kit table. A developer tree (P4PC_OVERRIDE_DIR) stands in for the disc; this driver writes its synthetic packs, so no retail
 * bytes are needed (tests/mod_anim_boot_test.py runs it).
 *
 *   mod_anim_boot_test fixture <developer dir>
 *   mod_anim_boot_test boot <packages root> <enabled ids> <unit> <item> [probe keys]
 *
 * fixture writes DATA/MODEL/PACK/BC001.PAC (member bc001.RMD, the host) and BC004.PAC (bc004.RMD, the donor) and a
 * BTL/BATTLE/MODEL.TBL whose row 4 holds a known pattern. boot prints "publish <rc>", then for a published admission "runtime <rc>",
 * "on <0|1>" and "kit <unit> <item> <name> animations <n> row <0|1>" or "kit none". */
#include "p4pc/anim_kit_hooks.h"
#include "p4pc/mod_anim_kit.h"
#include "p4pc/mod_setting_store.h"
#include "p4pc/os.h"
#include "p4pc/packages.h"
#include "../src/platform/models/p4model_retarget.h"
#include "package_boot_internal.h"
#include "p4model_kit_fixture.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void write_file(const char *root, const char *path, const uint8_t *data, size_t size)
{
    char full[1200];
    snprintf(full, sizeof full, "%s/%s", root, path);
    for (char *p = full + strlen(root) + 1; *p; ++p)
        if (*p == '/') {
            *p = 0;
            p4_os_mkdir(full);
            *p = '/';
        }
    FILE *f = fopen(full, "wb");
    assert(f);
    assert(fwrite(data, 1, size, f) == size);
    fclose(f);
}

/* A flat pack of one member: 252-byte name, u32 size, the payload, padded to 64 bytes. */
static void write_pack(const char *root, const char *path, const char *member, const Buf *payload)
{
    Buf pack;
    memset(&pack, 0, sizeof pack);
    uint8_t name[252] = {0};
    memcpy(name, member, strlen(member));
    put(&pack, name, sizeof name);
    p32(&pack, (uint32_t)payload->n);
    put(&pack, payload->p, payload->n);
    while (pack.n % 64) {
        const uint8_t zero = 0;
        put(&pack, &zero, 1);
    }
    write_file(root, path, pack.p, pack.n);
    free(pack.p);
}

/* p4_anim_kit_probe (data.luau's p4.data.kit) is asked while the tables build, before the resources phase cooks the kits: this handler
 * stands in for that moment and prints "probe <key> <0|1>" for each key of the optional last argument (comma separated). */
static const char *probeKeys; /* argv[6] of boot: an environment variable would not reach the phone runner */
static int probe_prepare(void *unused)
{
    (void)unused;
    const char *keys = probeKeys;
    while (keys && *keys) {
        const char *end = strchr(keys, ',');
        size_t n = end ? (size_t)(end - keys) : strlen(keys);
        char key[128];
        snprintf(key, sizeof key, "%.*s", (int)n, keys);
        printf("probe %s %d\n", key, p4_anim_kit_probe(key));
        keys += n + (end ? 1 : 0);
    }
    return p4_package_boot_provide(NULL);
}
static const P4PackageHandler probeHandler = {.name = "anim-probe-test", .prepare = probe_prepare, .boot_phase = P4_PACKAGE_BOOT_TABLES};

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "fixture")) {
        Buf host, donor;
        kit_fixture_pair(&host, &donor);
        write_pack(argv[2], "DATA/MODEL/PACK/BC001.PAC", "bc001.RMD", &host);
        write_pack(argv[2], "DATA/MODEL/PACK/BC004.PAC", "bc004.RMD", &donor);
        uint8_t *table = calloc(1, 4 + 11 * 332);
        for (unsigned i = 0; i < 332; ++i) table[4 + 4 * 332 + i] = (uint8_t)(i * 3 + 7);
        write_file(argv[2], "BTL/BATTLE/MODEL.TBL", table, 4 + 11 * 332);
        return 0;
    }
    if ((argc != 6 && argc != 7) || strcmp(argv[1], "boot")) {
        fprintf(stderr, "usage: mod_anim_boot_test fixture <dir> | boot <root> <enabled> <unit> <item> [probe keys]\n");
        return 2;
    }
    const uint32_t unit = (uint32_t)atoi(argv[4]), item = (uint32_t)atoi(argv[5]);
    probeKeys = argc == 7 ? argv[6] : NULL;
    p4_os_setenv("P4PC_CONFIG", "none", 1);
    p4_os_setenv("P4PC_MODS", "0", 1);
    p4_os_setenv("P4PC_PACKS", "0", 1);
    assert(!p4_package_handler_register(&p4_mod_settings_boot_provider)); /* the `when` gate */
    assert(!p4_package_handler_register(&p4_resources_animations_boot_provider));
    assert(!p4_package_handler_register(&probeHandler));
    /* the retail path's only cost: with nothing declared one word is zero before and after */
    assert(!p4_anim_kits_on && !p4_anim_kit_for(unit, item));
    P4PackageClient client = {.diagnostic_name = "anim boot fixture", .manifest_name = "mod.ini", .section = "[mod]",
                              .kind = P4_PACKAGE_MOD, .mount_files = 1};
    P4PackageRegistry *registry = NULL;
    assert(!p4_package_registry_load(&registry, &client, argv[2], argv[3]));
    int result = p4_package_registry_publish();
    printf("publish %d\n", result);
    if (result) {
        assert(!p4_anim_kits_on);
        fflush(stdout);
        return 0;
    }
    const P4PackageProvider *failed = NULL;
    const char *reason = NULL;
    result = p4_package_registry_runtime_materialize(&failed, &reason);
    printf("runtime %d %s\n", result, reason ? reason : "");
    printf("on %d\n", p4_anim_kits_on);
    const P4AnimKit *kit = p4_anim_kit_for(unit, item);
    if (kit) {
        size_t size = 0;
        const uint8_t *blob = p4_anim_kit_blob(kit, &size);
        assert(blob && !p4_kit_check(blob, size) && p4_anim_kits_unit(unit));
        printf("kit %u %u %s animations %u row %u\n", (unsigned)unit, (unsigned)item, p4_anim_kit_name(kit),
               (unsigned)p4_kit_header(blob)->animations, (unsigned)p4_kit_header(blob)->hasRow);
        /* the donor's row bytes are the table's row 4 (+0x1A..), and its kind byte the u16 at +0x14A */
        assert(p4_kit_header(blob)->hasKind && p4_kit_header(blob)->kind == (uint32_t)(((0x14Au * 3 + 7) & 0xFFu) | (((0x14Bu * 3 + 7) & 0xFFu) << 8)));
        if (p4_kit_header(blob)->hasRow)
            for (unsigned i = 0; i < P4_KIT_ROW_BYTES; ++i) assert(p4_kit_header(blob)->row[i] == (uint8_t)((P4_KIT_ROW_FIRST + i) * 3 + 7));
    } else {
        printf("kit none\n");
    }
    p4_anim_kits_session_end();
    assert(!p4_anim_kits_on);
    p4_package_registry_retire();
    fflush(stdout);
    return 0;
}
