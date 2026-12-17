/* Texts of Golden's battle that live in the executable (include/p4pc/golden_battle_text.h). */
#include "p4pc/golden_battle_text.h"
#include "p4pc/content_digest.h"
#include "p4pc/golden_source.h"
#include "golden_pe_data.h"
#include "../config/p4cfg.h"
#include <stdio.h>
#include <string.h>

#define EXE_SHA256 "0f327c7669e6cac72aaf355181b1e51edd12fee4d71709fc1802dbf0da70546e"
#define BANK_SHA256 "5b380af593e7ea927783309a74accd7e01791c5136a5d659586aac2e044fd558"
#define BANK_OFFSET 64192u   /* .xpdata, rva 0xA2FAC0 of the supported build */

static int fail(char *reason, size_t capacity, const char *text)
{
    if (reason && capacity) snprintf(reason, capacity, "%s", text);
    return -1;
}
int p4_golden_revival_bank_from_section(const uint8_t *section, size_t size, uint8_t out[P4_GOLDEN_REVIVAL_BANK_BYTES], char *reason, size_t capacity)
{
    char digest[65];
    if (!section || !out || size < (size_t)BANK_OFFSET + P4_GOLDEN_REVIVAL_BANK_BYTES) return fail(reason, capacity, "the executable's .xpdata section is too short for the revival bank");
    p4_content_digest(section + BANK_OFFSET, P4_GOLDEN_REVIVAL_BANK_BYTES, digest);
    if (strcmp(digest, BANK_SHA256)) return fail(reason, capacity, "the executable's revival bank is not the supported one");
    memcpy(out, section + BANK_OFFSET, P4_GOLDEN_REVIVAL_BANK_BYTES);
    if (reason && capacity) reason[0] = 0;
    return 0;
}
static int visit(const uint8_t *section, size_t size, void *context, char *reason, size_t capacity)
{
    return p4_golden_revival_bank_from_section(section, size, (uint8_t *)context, reason, capacity);
}
int p4_golden_revival_bank_read(uint8_t out[P4_GOLDEN_REVIVAL_BANK_BYTES], char *reason, size_t capacity)
{
    static const char *const names[] = {".xpdata"};
    char directory[1024], path[1100], exe_digest[65];
    if (p4_golden_locate(p4cfg_get("golden.install"), directory, sizeof directory)) return fail(reason, capacity, "no Golden install");
    if ((size_t)snprintf(path, sizeof path, "%s/P4G.exe", directory) >= sizeof path) return fail(reason, capacity, "the install path is too long");
    return p4_golden_pe_data(path, EXE_SHA256, names, 1, 0, visit, out, exe_digest, reason, capacity);
}
