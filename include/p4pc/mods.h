/* Opt-in player-code/file packages. Native engine packs use packages.h directly. */
#ifndef P4PC_MODS_H
#define P4PC_MODS_H
#include "p4pc/packages.h"
/* Stage independently selected player mods before the common global publish.
 * Empty/NULL enables nothing and performs no directory reads. */
int p4_mods_stage(const char *root, const char *enabled);
/* Also finds enabled ids among the mods shipped with the game (bundled_root,
 * read-only; a player installation of the same id wins). */
int p4_mods_stage_bundled(const char *root, const char *bundled_root, const char *enabled);
/* The bundled mod root: P4PC_BUNDLED_MOD_DIR when set (empty disables), else
 * the program's own `mods` directory. NULL when none. */
const char *p4_mods_bundled_root(char path[1200]);
/* Apply a persisted preference after staging, before common publication. */
int p4_mods_set_load_order(const char *ids);
/* Stages player configuration with the overriding P4PC_MODS=0 switch.
 * The startup owner stages engine packs separately, then publishes once. */
int p4_mods_init(void);
/* Before staging only.0 acknowledges a native refusal message and continues
 * with that mod disabled; no handler means strict atomic admission. */
typedef int (*P4ModRefusalFn)(const char *id, const char *reason, void *user);
int p4_mods_set_refusal_handler(P4ModRefusalFn callback, void *user);
size_t p4_mods_count(void);
const P4PackageInfo *p4_mods_info(size_t index);
int p4_mods_installations_scan(const char *root, P4PackageInstallationVisitor visitor, void *user);
/* The configured mods plus the bundled mods they require that are not listed (mods_config.c): returns `enabled`, or `out`
 * with the additions (also saved as mods.enabled, with the settings the requirements name written to the library's
 * settings file). p4_mods_auto_notices_record then leaves the "enabled automatically" notice on each added mod's page. */
const char *p4_mods_auto_enable_required(const char *root, const char *bundled_root, const char *enabled,
                                         char *out, size_t capacity);
void p4_mods_auto_notices_record(void);
/* Marks the settings that moved into mods of their own as handled (mods.migrated) without enabling anything: a start with no mod
 * enabled calls it so that a mod enabled later is not mistaken for an old player's (p4_mods_auto_enable_required runs the moves). */
void p4_mods_migrations_stamp(void);
int p4_mods_installations_scan_bundled(const char *root, const char *bundled_root,
                                       P4PackageInstallationVisitor visitor, void *user);
/* One mod folder against startup's own rules (p4_package_check_directory), for installers; changes nothing. */
int p4_mods_check_directory(const char *directory, P4PackageInfo *info, char *reason, size_t capacity);
/* Native Config discovery using the SAME env/INI/beside-INI root resolution
 * as init. Metadata only, independent of enabled list and kill switch; no VM,
 * payload inventory or activation. Implemented by the configuration frontend. */
int p4_mods_configured_installations_scan(P4PackageInstallationVisitor visitor, void *user);
size_t p4_mods_file_conflicts(void);
/* Player selector only. Fidelity harnesses use the common both-selector assert. */
void p4_mods_assert_disabled(void);
#endif
