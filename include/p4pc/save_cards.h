/* Memory cards on the desktop (docs/platform/saves_memcard.md, "Memory cards"; the Android launcher has the same idea, android/.../SaveCards.java).
 *
 * A card is a save root, the folder that is P4PC_SAVE_DIR (it holds mc0, with the 16 slots BASLUS-21782Save0..15). The default card is `save/` beside p4pc.ini, as
 * always; every other card is `cards/<name>/` beside it. The player picks one with `--card NAME`, `[game] card = NAME` or P4PC_CARD (in that order of precedence;
 * an explicit P4PC_SAVE_DIR still wins over all of them), and imports into it (`--import-save`), exports it (`--export-save FILE.zip`) and lists them (`--list-cards`)
 * from the command line. The name is a folder name the game makes itself, so only letters, digits, space, `_` and `-` are accepted. */
#ifndef P4PC_SAVE_CARDS_H
#define P4PC_SAVE_CARDS_H

#include <stddef.h>
#include <stdio.h>

#define P4CARDS_NAME_MAX 24

/* 1 for a usable card name: 1..24 of letters, digits, space, `_`, `-`; no space at either end; not "default" (that is the card without a name). */
static inline int p4cards_name_valid(const char *name)
{
    size_t n = 0;

    if (name == NULL || name[0] == '\0' || name[0] == ' ') {
        return 0;
    }
    for (; name[n] != '\0'; n++) {
        const char c = name[n];

        if (n >= P4CARDS_NAME_MAX || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '_' || c == '-')) {
            return 0;
        }
    }
    if (name[n - 1] == ' ') {
        return 0;
    }
    return !(n == 7 && name[0] == 'd' && name[1] == 'e' && name[2] == 'f' && name[3] == 'a' && name[4] == 'u' && name[5] == 'l' && name[6] == 't');
}

/* The save root of card `name` beside `profile_dir` (no trailing slash): NULL or "" gives <profile>/save, a name <profile>/cards/<name>. 0, or -1 for an invalid
 * name or when `out` is too small. */
static inline int p4cards_root(const char *profile_dir, const char *name, char *out, size_t cap)
{
    int n;

    if (profile_dir == NULL || profile_dir[0] == '\0') {
        return -1;
    }
    if (name == NULL || name[0] == '\0') {
        n = snprintf(out, cap, "%s/save", profile_dir);
    } else if (p4cards_name_valid(name)) {
        n = snprintf(out, cap, "%s/cards/%s", profile_dir, name);
    } else {
        return -1;
    }
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

/* The card name the player chose: P4PC_CARD, else `game.card` of the settings; "" for the default card. */
const char *p4cards_chosen(void);

/* Takes every `--card NAME` pair out of argv (argc is reduced, argv[argc] stays NULL) and puts the last name in `name`. Returns the number of pairs removed, or -1
 * when one has no usable name (argv is left as it was). */
int p4cards_strip_card(int *argc, char **argv, char *name, size_t cap);

/* Handles `--card NAME` (anywhere in argv: it is removed, argc is reduced and P4PC_CARD is set), then the commands `--list-cards` and
 * `--export-save FILE.zip`. Returns -1 when argv holds no such command (the game starts), else the process exit status. */
int p4cards_cli(int *argc, char **argv);

/* Calls visit(name, saves) for the default card ("default") and every card folder below <profile>/cards, in name order. 0, or -1. */
typedef void (*P4CardsVisit)(const char *name, int saves, void *user);
int p4cards_list(const char *profile_dir, P4CardsVisit visit, void *user);

/* Writes a zip of the save folders of the card folder `mc0` (BASLUS-21782SaveN/<every file>) to `zip_path` (never overwrites an existing file; written under a
 * temporary name first). Returns the number of saves, or -1 with a short reason in `message`; 0 saves is an error too: there is nothing to export. */
int p4cards_export(const char *mc0, const char *zip_path, char *message, size_t cap);

#endif
