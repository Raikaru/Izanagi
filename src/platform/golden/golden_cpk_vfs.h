#ifndef P4_GOLDEN_CPK_VFS_H
#define P4_GOLDEN_CPK_VFS_H
/* Active source is Golden-only. Dormant registration is for PS2 witnesses. */
int p4_golden_cpk_vfs_start(void);
int p4_golden_cpk_vfs_register(const char *directory, int hybrid);
int p4_golden_cpk_vfs_register_dormant(const char *directory);
int p4_golden_cpk_vfs_dormant_requested(void);
int p4_golden_cpk_vfs_start_dormant(void);
/* Load-time BF gate (owner ruling G-D1): answers whether the PS2 command tables implement a command.
 * Without a provider every BF script is refused (fail closed). */
typedef int (*P4GoldenVfsBfPresent)(void *context, const char *key, unsigned group, unsigned index);
void p4_golden_cpk_vfs_set_bf_presence(P4GoldenVfsBfPresent present, void *context);
/* The live provider (golden_vm_native.c): PS2 command tables from guest memory, plus the twelve Golden-only
 * AI commands for battle scripts only. */
int p4_golden_vm_native_bf_present(void *context, const char *key, unsigned group, unsigned index);
#endif
