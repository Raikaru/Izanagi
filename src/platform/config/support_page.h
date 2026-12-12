/* The in-game Config's SUPPORT page: save a crash report, check for a newer release (docs/platform/diagnostics.md). */
#ifndef P4PC_CONFIG_SUPPORT_PAGE_H
#define P4PC_CONFIG_SUPPORT_PAGE_H

#include <stddef.h>
#include <stdint.h>

/* Opens a folder (is_folder 1, a path) or an address (0) for the player: the file manager or the browser. 0, or -1. A test supplies its own. */
typedef int (*P4SupportOpener)(const char *what, int is_folder, void *user);

/* What F12 needs from the rest of the game, so the page logic stays testable on its own (src/platform/diag/p4f12_glue.c supplies the real ones; any may be NULL:
 * no picture, no area line, no on-screen notice). */
typedef struct P4SupportF12 {
    int (*snapshot_request)(const char *png_path); /* asks for the next presented frame as a PNG at the path; 0, or -1 */
    int (*snapshot_state)(void);                   /* 0 none asked, 1 waiting, 2 written, -1 failed */
    void (*context)(char *out, size_t capacity);   /* "area: ..." lines about where in the game the player is */
    void (*notice)(const char *head, const char *body, int is_error); /* the on-screen message (a toast, two short lines) */
    void (*bundled_mods)(char *out, size_t capacity);                  /* the folder of the mods that ship with the game ("" when unknown) */
} P4SupportF12;

typedef struct P4SupportConfig {
    const char *dir;     /* the profile folder: p4pc.ini, the logs and crash-reports/ */
    const char *version; /* this build's release ("v0.1.5"), or NULL */
    P4SupportOpener opener;
    void *opener_user;
    P4SupportF12 f12;
    uint64_t (*now_ms)(void); /* NULL: the real clock; a test supplies its own */
    int f12_only;             /* a harness run: F12 works, the SUPPORT page and the update check are not there */
} P4SupportConfig;

/* A desktop player run (no test switch): starts the update check when it is due and registers the SUPPORT page and its root row. Does nothing for a gate, a
 * test, or Android (its launcher has both). Call once, after the log is rotated. */
void p4support_init(void);

/* The part the unit test calls: registers the page and the row for `config`. 0, or -1. */
int p4support_register(const P4SupportConfig *config);
void p4support_unregister_for_test(void);

/* F12 (docs/platform/diagnostics.md, "F12"): the player's own report, on the key. The first press asks for the picture of the next frame; once it is there (or
 * after two seconds without one) p4support_update writes the zip into crash-reports/ and shows where. A second press while the notice is up opens the folder.
 * p4support_f12 is called from the event pump; p4support_update from the end of each game update (the notice and the zip are made there, between frames). */
int p4support_set_f12(const P4SupportF12 *f12); /* after p4support_init: what F12 uses of the game; 0, or -1 when the support layer is not running */
void p4support_f12(void);
void p4support_update(void);
/* The report's folder, for the notice and the tests: "" until a report was saved this run. */
const char *p4support_last_report(void);

#endif
