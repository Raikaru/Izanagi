/* The player's data folder: SDL's per-user folder (SDL_GetPrefPath), or, when a launcher hands one over, that.
 *
 * RecompLauncher (https://recomplauncher.com) installs the port into a folder of its own and moves, backs up and uninstalls that folder as a whole. It
 * starts the game with RECOMPLAUNCHER_DATA set to the one folder everything the game makes must go to, so the settings (p4pc.ini), the saves, the logs, the
 * mods and every cache stay with the install and not in %APPDATA% / ~/.local/share / ~/Library. p4_pref_path is SDL_GetPrefPath with that rule:
 *
 *   RECOMPLAUNCHER_DATA unset or empty   exactly SDL_GetPrefPath("p4pc", app)
 *   RECOMPLAUNCHER_DATA=<dir>            "<dir>/" for the settings folder (app "Persona4"), "<dir>/<app>/" for the others ("Persona4Image", ...),
 *                                        created when it is missing
 *
 * The result ends in a path separator and is freed with SDL_free, as SDL_GetPrefPath's is. A launched game is also `p4_launcher_managed`: it must not
 * update itself (the launcher installs every release; src/platform/diag/p4update.c). Header-only like hostpath.h; a user links SDL anyway. */
#ifndef P4PC_PREFPATH_H
#define P4PC_PREFPATH_H

#include <string.h>

#include <SDL3/SDL.h>

#include "hostpath.h" /* the same folder: a file that has no -I include still finds it */

/* 1 when RecompLauncher started this process (RECOMPLAUNCHER is set to anything but empty or 0). */
static inline int p4_launcher_managed(void)
{
    const char *v = p4_host_getenv("RECOMPLAUNCHER");

    return v != NULL && v[0] != '\0' && strcmp(v, "0") != 0;
}

/* The settings folder of app "Persona4" and the sibling folders of the other apps; see the header comment. NULL when there is none. */
static inline char *p4_pref_path(const char *app)
{
    const char *data = p4_host_getenv("RECOMPLAUNCHER_DATA");
    char *path = NULL;

    if (data == NULL || data[0] == '\0') {
        return SDL_GetPrefPath("p4pc", app);
    }
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    const size_t n = strlen(data);
    const char *tail = (data[n - 1] == '/' || data[n - 1] == '\\') ? "" : (sep == '/' ? "/" : "\\");

    if (app == NULL || strcmp(app, "Persona4") == 0) {
        if (SDL_asprintf(&path, "%s%s", data, tail) < 0) {
            return NULL;
        }
    } else if (SDL_asprintf(&path, "%s%s%s%c", data, tail, app, sep) < 0) {
        return NULL;
    }
    if (!SDL_CreateDirectory(path)) {
        SDL_free(path);
        return NULL;
    }
    return path;
}

#endif
