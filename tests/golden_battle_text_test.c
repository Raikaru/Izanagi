/* The executable-resident revival bank (src/platform/golden/golden_battle_text.c): the section check refuses anything that is not the supported bank; with the owner's bank bytes
 * (P4PC_GOLDEN_REVIVAL_BANK names a file of them) the real span is accepted at its offset and the three records are the ones the prompt reads. */
#include "p4pc/golden_battle_text.h"
#include "p4pc/golden_difficulty_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

/* no install here: the locator and the executable reader are stubs */
int p4_golden_locate(const char *configured, char *out, size_t capacity) { (void)configured; (void)out; (void)capacity; return -1; }
const char *p4cfg_get(const char *key) { (void)key; return NULL; }
int p4_golden_pe_data(const char *path, const char *expected_exe, const char *const *names, size_t count, int virtual_extent,
    int (*visit)(const uint8_t *, size_t, void *, char *, size_t), void *context, char exe_digest[65], char *reason, size_t capacity)
{ (void)path; (void)expected_exe; (void)names; (void)count; (void)virtual_extent; (void)visit; (void)context; (void)exe_digest; (void)reason; (void)capacity; return -1; }

int main(void)
{
    static uint8_t section[64192 + 361 + 64];
    uint8_t out[P4_GOLDEN_REVIVAL_BANK_BYTES];
    char reason[160];
    const char *path = getenv("P4PC_GOLDEN_REVIVAL_BANK");
    CHECK(p4_golden_revival_bank_from_section(NULL, 0, out, reason, sizeof reason) == -1 && reason[0]);
    CHECK(p4_golden_revival_bank_from_section(section, 64192 + 360, out, reason, sizeof reason) == -1);
    CHECK(p4_golden_revival_bank_from_section(section, sizeof section, out, reason, sizeof reason) == -1 && strstr(reason, "supported"));   /* zeros are not the bank */
    CHECK(p4_golden_revival_bank_read(out, reason, sizeof reason) == -1);                                                                     /* no install: the PS2 bank stays */
    if (path && *path) {
        FILE *f = fopen(path, "rb");
        uint8_t bank[361];
        P4GoldenMessage message;
        P4GoldenModePage page;
        CHECK(f && fread(bank, 1, 361, f) == 361);
        fclose(f);
        memcpy(section + 64192, bank, 361);
        CHECK(p4_golden_revival_bank_from_section(section, sizeof section, out, reason, sizeof reason) == 0 && !memcmp(out, bank, 361));
        section[64192 + 200] ^= 1;
        CHECK(p4_golden_revival_bank_from_section(section, sizeof section, out, reason, sizeof reason) == -1);
        CHECK(!p4_golden_message_open(bank, 361, &message) && message.dialogs == 3);
        CHECK(!p4_golden_mode_page_text(&message, 0, 0, NULL, &page) && !strcmp(page.line[0], "Yes"));
        CHECK(!p4_golden_mode_page_text(&message, 1, 0, NULL, &page) && page.count == 2 && strstr(page.line[1], "pocket"));
        CHECK(!p4_golden_mode_page_text(&message, 2, 0, NULL, &page) && page.count == 2 && strstr(page.line[0], "retry this battle") && strstr(page.line[1], "Retry?"));
    }
    puts("golden_battle_text_test: ok");
    return 0;
}
