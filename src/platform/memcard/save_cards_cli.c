/* The memory-card command line (include/p4pc/save_cards.h): --card, --list-cards, --export-save. Kept apart from save_cards.c so that file's unit test needs
 * neither the settings nor the importer. */
#include "p4pc/save_cards.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "../config/p4cfg.h"
#include "p4pc/hostpath.h"
#include "p4pc/os.h"
#include "p4pc/prefpath.h"
#include "p4pc/save_import.h"

int p4save_default_card(char *card, size_t cap); /* import_entry.c */

const char *p4cards_chosen(void)
{
    const char *env = p4_host_getenv("P4PC_CARD");

    if (env != NULL && env[0] != '\0') {
        return env;
    }
    p4cfg_load();
    env = p4cfg_str("game.card", NULL);
    return env != NULL && env[0] != '\0' ? env : "";
}

/* ---- the command line ---- */

static void print_card(const char *name, int saves, void *user)
{
    (void)user;
    printf("%s\t%d save%s\n", name, saves, saves == 1 ? "" : "s");
}

static int profile_dir(char *dir, size_t cap)
{
    const char *cfg;
    char *slash;

    p4cfg_load();
    cfg = p4cfg_path();
    if (cfg == NULL) { /* no settings file yet: the folder the game would make it in */
        char *pref = p4_pref_path("Persona4");
        int n = pref != NULL ? snprintf(dir, cap, "%s", pref) : -1;

        SDL_free(pref);
        if (n <= 0 || (size_t)n >= cap) {
            return -1;
        }
        while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) {
            dir[--n] = '\0';
        }
        return 0;
    }
    if (strlen(cfg) >= cap) {
        return -1;
    }
    strcpy(dir, cfg);
    slash = strrchr(dir, '/');
    if (slash == NULL || (strrchr(dir, '\\') != NULL && strrchr(dir, '\\') > slash)) {
        slash = strrchr(dir, '\\');
    }
    if (slash == NULL) {
        return -1;
    }
    *slash = '\0';
    return 0;
}

int p4cards_cli(int *argc, char **argv)
{
    char card[P4CARDS_NAME_MAX + 1];
    const int stripped = p4cards_strip_card(argc, argv, card, sizeof card); /* --card NAME: taken out of argv wherever it stands */

    if (stripped < 0) {
        fprintf(stderr, "p4pc: --card needs a name of letters, digits, spaces, _ or - (at most %d)\n", P4CARDS_NAME_MAX);
        return 2;
    }
    if (stripped > 0) {
        p4_os_setenv("P4PC_CARD", card, 1);
    }
    if (*argc >= 2 && strcmp(argv[1], "--list-cards") == 0) {
        char dir[1100];

        if (*argc != 2 || profile_dir(dir, sizeof dir) != 0) {
            fprintf(stderr, "usage: p4pc --list-cards\n");
            return 2;
        }
        return p4cards_list(dir, print_card, NULL) == 0 ? 0 : 1;
    }
    if (*argc >= 2 && strcmp(argv[1], "--export-save") == 0) {
        char card[2048], message[512];
        const char *name = p4cards_chosen();

        if (*argc != 3) {
            fprintf(stderr, "usage: p4pc --export-save FILE.zip [--card NAME]\n");
            return 2;
        }
        if (name[0] != '\0' && !p4cards_name_valid(name)) {
            fprintf(stderr, "p4pc: the memory card name %s is not usable\n", name);
            return 2;
        }
        if (p4save_default_card(card, sizeof card) != 0) {
            fprintf(stderr, "p4pc: cannot locate the save folder\n");
            return 1;
        }
        {
            const int n = p4cards_export(card, argv[2], message, sizeof message);

            fprintf(n > 0 ? stdout : stderr, "p4pc: %s\n", message);
            return n > 0 ? 0 : 1;
        }
    }
    return -1;
}
