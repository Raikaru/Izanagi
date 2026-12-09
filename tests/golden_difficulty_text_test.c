/* A page of a Golden dialog as plain lines (src/platform/golden/golden_difficulty_text.c), over the owner's real mode_init.bmd / mode_init_help.bmd when
 * P4PC_GOLDEN_MODEINIT_BMD / P4PC_GOLDEN_MODEINIT_HELP_BMD name them; refusals are checked without a file. */
#include "p4pc/golden_difficulty_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static uint8_t *slurp(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *bytes;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    bytes = malloc((size_t)n);
    if (!bytes || fread(bytes, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(bytes); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return bytes;
}
int main(void)
{
    P4GoldenModePage page;
    P4GoldenMessage m;
    const char *path = getenv("P4PC_GOLDEN_MODEINIT_BMD"), *help_path = getenv("P4PC_GOLDEN_MODEINIT_HELP_BMD");
    size_t size;
    uint8_t *bytes;
    CHECK(p4_golden_mode_page_text(NULL, 0, 0, NULL, &page) != NULL);
    memset(&m, 0, sizeof m);
    CHECK(p4_golden_mode_page_text(&m, 0, 0, NULL, &page) != NULL);
    if (!path || !*path) { fprintf(stderr, "no P4PC_GOLDEN_MODEINIT_BMD: real-file check skipped\n"); puts("golden_difficulty_text_test: ok (refusals only)"); return 0; }
    bytes = slurp(path, &size);
    CHECK(bytes && !p4_golden_message_open(bytes, size, &m));
    CHECK(m.dialogs == 9);
    /* the selection dialog holds the five names as stylised codes: decoded to ASCII capitals */
    {
        static const char *const names[5] = {"VERY EASY", "EASY", "NORMAL", "HARD", "VERY HARD"};
        for (unsigned i = 0; i < 5; ++i) {
            CHECK(!p4_golden_mode_page_text(&m, 2, (uint16_t)i, NULL, &page));
            CHECK(page.count == 1 && !strcmp(page.line[0], names[i]));
        }
        CHECK(p4_golden_mode_page_text(&m, 2, 5, NULL, &page) != NULL);
    }
    /* the intro pages wait for the button; the confirmation inserts the chosen name at the variable control; Yes / No are the first two pages of dialog 0 */
    CHECK(!p4_golden_mode_page_text(&m, 1, 0, NULL, &page) && page.wait && page.count == 2);
    CHECK(!p4_golden_mode_page_text(&m, 3, 1, "HARD", &page) && page.wait && page.count == 1 && strstr(page.line[0], "HARD") && strstr(page.line[0], "difficulty"));
    CHECK(!p4_golden_mode_page_text(&m, 7, 1, "VERY EASY", &page) && strstr(page.line[0], "VERY EASY"));
    CHECK(!p4_golden_mode_page_text(&m, 0, 0, NULL, &page) && page.count == 1 && !strcmp(page.line[0], "Yes"));
    CHECK(!p4_golden_mode_page_text(&m, 0, 1, NULL, &page) && !strcmp(page.line[0], "No"));
    CHECK(p4_golden_mode_page_text(&m, 9, 0, NULL, &page) != NULL);
    free(bytes);
    if (help_path && *help_path) {
        bytes = slurp(help_path, &size);
        CHECK(bytes && !p4_golden_message_open(bytes, size, &m) && m.dialogs == 5);
        for (unsigned i = 0; i < 5; ++i) CHECK(!p4_golden_mode_page_text(&m, i, 0, NULL, &page) && page.count >= 2 && page.wait);
        free(bytes);
    }
    puts("golden_difficulty_text_test: ok");
    return 0;
}
