/* The in-game difficulty change as Config rows (include/p4pc/golden_difficulty_rows.h): registers the seven rows with the settings registry in Golden mode. */
#include "p4pc/golden_difficulty_settings.h"
#include "p4pc/game_mode.h"
#include "p4pc/golden_difficulty_native.h"
#include "p4pc/golden_difficulty_rows.h"
#include "p4pc/golden_difficulty_text.h"
#include "p4pc/golden_message.h"
#include "p4pc/settings.h"
#include "golden_cpk_vfs.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static P4GoldenModeTable table;
static int table_ready;
static char names[P4_GOLDEN_MODE_PRESETS][P4_MODE_TEXT_LINE];
static int names_ready;
static char labels[P4_MODE_ROW_COUNT][64];

static const P4GoldenModeTable *the_table(void) { return table_ready ? &table : NULL; }
static int the_word(void) { return p4_golden_difficulty_word(); }
static void store_word(int word) { p4_golden_difficulty_set_word(word); }
static const char *name_of(unsigned preset) { return names_ready && preset < P4_GOLDEN_MODE_PRESETS ? names[preset] : NULL; }
static P4GoldenModeRowsEnv env;

static int available(void *userdata) { (void)userdata; return p4_golden_mode_rows_available(&env); }
static void format(char *value, size_t capacity, void *userdata) { p4_golden_mode_rows_value(&env, (unsigned)(uintptr_t)userdata, value, capacity); }
static void adjust(int direction, void *userdata)
{
    const unsigned row = (unsigned)(uintptr_t)userdata;
    if (!p4_golden_mode_rows_available(&env)) return;
    p4_golden_mode_rows_adjust(&env, row, direction);
    if (direction) fprintf(stderr, "Golden difficulty: Config row %u changed, the word is now %d%c", row, p4_golden_difficulty_word(), 10);
}
static int read_names(void)
{
    unsigned char *bytes = NULL;
    size_t size = 0;
    P4GoldenMessage message;
    int result = -1;
    if (p4_golden_vfs_read_member("title/mode_init.arc/mode_init.bmd", &bytes, &size) || p4_golden_message_open(bytes, size, &message)) goto done;
    for (unsigned i = 0; i < P4_GOLDEN_MODE_PRESETS; ++i) {
        P4GoldenModePage page;
        if (p4_golden_mode_page_text(&message, 2, (uint16_t)i, NULL, &page) || page.count != 1) goto done;
        snprintf(names[i], sizeof names[i], "%s", page.line[0]);
    }
    result = 0;
done:
    free(bytes);
    return result;
}
void p4_golden_difficulty_settings_init(void)
{
    static int initialised;
    unsigned char *bytes = NULL;
    size_t size = 0;
    char reason[160] = "";
    if (initialised || p4_game_mode() != P4_GAME_MODE_GOLDEN) return;
    initialised = 1;
    if (p4_golden_vfs_read_member("init_free.bin/title/mode_custom.arc/modeTable.bin", &bytes, &size) ||
        p4_golden_mode_table_parse(bytes, size, &table, reason, sizeof reason)) {
        fprintf(stderr, "Golden difficulty: the table of the Config rows could not be read%s%s, no rows%c", reason[0] ? ": " : "", reason, 10);
        free(bytes);
        return;
    }
    free(bytes);
    table_ready = 1;
    names_ready = read_names() == 0;
    env = (P4GoldenModeRowsEnv){the_table, p4_golden_difficulty_flag_io(), p4_golden_difficulty_change_allowed, the_word, store_word, name_of};
    for (unsigned row = 0; row < P4_MODE_ROW_COUNT; ++row) {
        P4SettingsEntry entry;
        p4_golden_mode_rows_label(&env, row, labels[row], sizeof labels[row]);
        memset(&entry, 0, sizeof entry);
        entry.label = labels[row];
        entry.format = format;
        entry.adjust = adjust;
        entry.userdata = (void *)(uintptr_t)row;
        entry.description = row == P4_MODE_ROW_DIFFICULTY ? "Left / Right: the five difficulties." :
            "Left / Right: change this setting.";
        entry.available = available;
        if (p4_settings_register(&entry)) fprintf(stderr, "Golden difficulty: Config row %u could not be registered%c", row, 10);
    }
}
