/* Golden's difficulty (P4G.exe, the 2020 Steam build, read statically): the presets, the six custom columns and what the ten flags 4100..4109 do.
 *
 * Facts (docs/golden_mode/specs/re/difficulty-golden-vs-ps2.md):
 *  - modeTable.bin (title/mode_init.arc and title/mode_custom.arc of init_free.bin carry the same bytes) is a container of eight named records: a u32 count, then per record a 32-byte name,
 *    a u32 payload size and the payload. `modeListTable.dat` is six columns (damage taken, damage given, EXP won, money won, retries in dungeons, retries in battles), each
 *    {name[32], u16 option count, u16 column index, then (u32 label, u32 flag) per option}; `modePresetTable_{SAFETY,EASY,NORMAL,HARD,RISKY}.dat` hold the six flags the preset sets
 *    (payload + 16; 0 = none). SAFETY is "Very Easy", RISKY "Very Hard" in the English texts.
 *  - The applier (0x719780) clears every flag a column can set, then sets the preset's flag of each column, and stores preset + 1 in the difficulty word (play data +0x14EC + 0x1FC =
 *    script value 127). The custom page's applier (0x71CCC0) recomputes the word from the chosen options: 1..5 when every column matches preset 0..4, else 0 (custom).
 *  - The flag effects are four tiny readers (0x490E70, 0x490EB0, 0x490EF0, 0x490F30, 0x490F70, all inlined into their users): damage taken x1.6 (flag 4100) or x0.5 (4101, 4100 wins), damage
 *    given x0.8 (4103) or x2.0 (4102, 4103 wins), EXP x0.4 (4105) or x3.0 (4104, 4105 wins), money x0.4 (4107) or x5.0 (4106, 4107 wins), retry in battle = flag 4109 (set = the party is revived), retry in a dungeon
 *    allowed while flag 4108 is CLEAR (field.bf procedure 0, dng_decease, words 22..37: Continue is offered when `1 != BIT_CHK(4108)`; Very Hard sets it). EXP and money amounts are `(int)((float)base * factor)` (the truncating _ftol at 0x934E90).
 * Pure functions: no guest memory, no files. */
#ifndef P4PC_GOLDEN_DIFFICULTY_H
#define P4PC_GOLDEN_DIFFICULTY_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    P4_GOLDEN_MODE_FLAG_FIRST = 4100,
    P4_GOLDEN_MODE_FLAG_COUNT = 10,
    P4_GOLDEN_FLAG_TAKEN_UP = 4100,     /* enemies deal x1.6 */
    P4_GOLDEN_FLAG_TAKEN_DOWN = 4101,   /* enemies deal x0.5 */
    P4_GOLDEN_FLAG_GIVEN_UP = 4102,     /* the party deals x2.0 */
    P4_GOLDEN_FLAG_GIVEN_DOWN = 4103,   /* the party deals x0.8 */
    P4_GOLDEN_FLAG_EXP_UP = 4104,       /* x3.0 */
    P4_GOLDEN_FLAG_EXP_DOWN = 4105,     /* x0.4 */
    P4_GOLDEN_FLAG_MONEY_UP = 4106,     /* x5.0 */
    P4_GOLDEN_FLAG_MONEY_DOWN = 4107,   /* x0.4 */
    P4_GOLDEN_FLAG_DUNGEON_RETRY_OFF = 4108,   /* set: no Continue after a wipe in a dungeon (Very Hard) */
    P4_GOLDEN_FLAG_BATTLE_RETRY = 4109,        /* set: the party is revived after a wipe in a battle (Very Easy) */
    P4_GOLDEN_VALUE_DIFFICULTY = 127,   /* script value index of the difficulty word (play data +0x14EC + 0x1FC) */
    P4_GOLDEN_MODE_COLUMNS = 6,
    P4_GOLDEN_MODE_OPTIONS = 3,
    P4_GOLDEN_MODE_PRESETS = 5,
    P4_GOLDEN_MODE_NAME = 33
};
/* The difficulty word: 0 = custom, then the presets in the table's order. */
enum {
    P4_GOLDEN_DIFFICULTY_CUSTOM = 0, P4_GOLDEN_DIFFICULTY_VERY_EASY = 1, P4_GOLDEN_DIFFICULTY_EASY = 2,
    P4_GOLDEN_DIFFICULTY_NORMAL = 3, P4_GOLDEN_DIFFICULTY_HARD = 4, P4_GOLDEN_DIFFICULTY_VERY_HARD = 5
};

/* The ten flags as one word: bit i is flag 4100 + i. */
typedef uint32_t P4GoldenModeBits;
float p4_golden_difficulty_damage_taken(P4GoldenModeBits bits);
float p4_golden_difficulty_damage_given(P4GoldenModeBits bits);
float p4_golden_difficulty_exp(P4GoldenModeBits bits);
float p4_golden_difficulty_money(P4GoldenModeBits bits);
int p4_golden_difficulty_battle_retry(P4GoldenModeBits bits);
/* 1 while Continue is offered after a wipe in a dungeon: flag 4108 clear. */
int p4_golden_difficulty_dungeon_retry(P4GoldenModeBits bits);
/* The factor of a hit: an enemy source takes the "damage taken" factor, a party source the "damage given" one. */
float p4_golden_difficulty_damage_factor(P4GoldenModeBits bits, int enemy_source);
/* An EXP or money amount: (int)((float)base * factor), the truncating conversion the exe uses. */
int32_t p4_golden_difficulty_scale(int32_t base, float factor);

typedef struct P4GoldenModeColumn {
    char name[P4_GOLDEN_MODE_NAME];
    unsigned count;                                  /* options: 3 (down/normal/up style) or 2 */
    uint32_t label[P4_GOLDEN_MODE_OPTIONS];          /* the option's label word (what the custom page draws for it) */
    uint32_t flag[P4_GOLDEN_MODE_OPTIONS];           /* the flag the option sets, 0 = none */
} P4GoldenModeColumn;
typedef struct P4GoldenModeTable {
    char init_title[P4_GOLDEN_MODE_NAME], custom_title[P4_GOLDEN_MODE_NAME];
    unsigned columns;
    P4GoldenModeColumn column[P4_GOLDEN_MODE_COLUMNS];
    uint32_t preset[P4_GOLDEN_MODE_PRESETS][P4_GOLDEN_MODE_COLUMNS];   /* SAFETY, EASY, NORMAL, HARD, RISKY: the flag per column, 0 = none */
} P4GoldenModeTable;
/* Parses modeTable.bin. 0, or -1 with `reason` for anything that does not have the layout above (every length is bounded, every name must be present once). */
int p4_golden_mode_table_parse(const uint8_t *blob, size_t size, P4GoldenModeTable *out, char *reason, size_t capacity);

typedef struct P4GoldenModeFlags {
    uint32_t (*get)(void *user, int32_t id);
    void (*set)(void *user, int32_t id, int enabled);
    void *user;
} P4GoldenModeFlags;
/* 0x719780: clears every flag any column can set, sets the preset's (0..4), returns the difficulty word (preset + 1). -1 for a bad preset. */
int p4_golden_mode_apply_preset(const P4GoldenModeTable *table, const P4GoldenModeFlags *flags, unsigned preset);
/* The option each column shows for the current flags (the first option whose flag is set, else the option with no flag; -1 when a column has none). */
void p4_golden_mode_selection(const P4GoldenModeTable *table, const P4GoldenModeFlags *flags, int selection[P4_GOLDEN_MODE_COLUMNS]);
/* 0x71CCC0: the word for chosen options: 1..5 when every column matches preset 0..4, else 0 (custom). */
int p4_golden_mode_word_for(const P4GoldenModeTable *table, const int selection[P4_GOLDEN_MODE_COLUMNS]);
/* Applies one column's option (0x71CCC0's first half, one column): clears the column's flags, sets the option's. */
void p4_golden_mode_apply_option(const P4GoldenModeTable *table, const P4GoldenModeFlags *flags, unsigned column, unsigned option);

#ifdef __cplusplus
}
#endif
#endif
