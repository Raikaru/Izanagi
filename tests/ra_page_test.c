/* The Config RETROACHIEVEMENTS page (src/platform/ra/p4ra_page.c), driven through the provider callbacks exactly as the native Config calls them (count, row, find,
 * adjust, detail, opened, closed), against a stand-in for the controls (p4ra_ctl.h). What it proves:
 *   - signed out: user name and password rows (typed a character at a time with Left/Right and Add, the way a controller types), a Sign In row that stays disabled until both are
 *     there, the Casual line, the credit; the password is only ever shown as stars, is handed to the sign-in call once, is wiped right after it and when the page closes;
 *   - signed in: "Signed in as <user>" and Sign Out; the on/off switch; every state's status text (off, refused with a reason, signed out, signing in, signed in, loading, active, no
 *     set, sign-in failed);
 *   - the achievements page lists every achievement by group in the order Almost There, Locked, Unlocked with title, points and description, folded to the game's glyphs;
 *   - every string the page gives the native layer is printable ASCII within the layer's bounds. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/platform/ra/p4ra_ctl.h"
#include "../src/platform/ra/p4ra_page.h"
#include "p4pc/settings.h"
#include "p4pc/settings_pages.h"

static int failures;

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                  \
        }                                                                \
    } while (0)

/* ---- the Config's registry, as a stand-in ---- */
#define PAGES 8
static P4SettingsPage pages[PAGES];
static int page_count;
static P4SettingsEntry entry;
static int entry_registered;
static char message[256], opened_key[64];
static int back_calls;

int p4_settings_page_register(const P4SettingsPage *p)
{
    CHECK(page_count < PAGES);
    pages[page_count++] = *p;
    return 0;
}
int p4_settings_page_unregister(const char *key)
{
    int i;

    for (i = 0; i < page_count; i++) {
        if (!strcmp(pages[i].key, key)) {
            pages[i] = pages[--page_count];
            return 0;
        }
    }
    return -1;
}
int p4_settings_register(const P4SettingsEntry *e)
{
    entry = *e;
    entry_registered++;
    return 0;
}
int p4_settings_page_open(const char *key)
{
    snprintf(opened_key, sizeof opened_key, "%s", key);
    return 0;
}
int p4_settings_page_back(void)
{
    back_calls++;
    return 0;
}
void p4_settings_message(const char *m)
{
    snprintf(message, sizeof message, "%s", m);
}
int p4_settings_active(void)
{
    return 1;
}

/* ---- the controls, as a stand-in ---- */
static P4RaPageInfo info;
static int enabled_calls, last_enabled, signin_calls, signout_calls, signin_result;
static char signin_user[100], signin_pass[200];
static const char *saved_user = "";
static struct {
    const char *group, *title, *desc, *progress;
    unsigned points;
    int unlocked;
} list[] = {
    {"Almost There", "Nearly", "8 of 10 done", "8/10", 5, 0},
    {"Locked", "Locked one", "needs doing", "", 10, 0},
    {"Locked", "Caf\xC3\xA9 \xE2\x80\x93 locked", "a tricky \"quoted\" one", "", 15, 0},
    {"Unlocked", "Done", "finished", "", 2, 1},
};

void p4ra_ctl_info(P4RaPageInfo *out)
{
    *out = info;
}
int p4ra_ctl_set_enabled(int on)
{
    enabled_calls++;
    last_enabled = on;
    if (info.blocked) {
        return -1;
    }
    info.enabled = on;
    info.revision++;
    return 0;
}
int p4ra_ctl_sign_in(const char *user, const char *password)
{
    signin_calls++;
    snprintf(signin_user, sizeof signin_user, "%s", user);
    snprintf(signin_pass, sizeof signin_pass, "%s", password);
    return signin_result;
}
void p4ra_ctl_sign_out(void)
{
    signout_calls++;
    info.state = P4RA_STATE_SIGNED_OUT;
    info.user[0] = '\0';
    info.revision++;
}
int p4ra_ctl_list(P4RaListFn fn, void *user)
{
    unsigned i;

    for (i = 0; i < sizeof list / sizeof list[0]; i++) {
        P4RaAchievement a;

        a.group = list[i].group;
        a.id = 100 + i;
        a.title = list[i].title;
        a.description = list[i].desc;
        a.points = list[i].points;
        a.unlocked = list[i].unlocked;
        a.progress = list[i].progress;
        fn(&a, user);
    }
    return (int)(sizeof list / sizeof list[0]);
}
const char *p4ra_ctl_saved_user(void)
{
    return saved_user;
}

/* ---- helpers ---- */

static P4SettingsPage *page_of(const char *key)
{
    int i;

    for (i = 0; i < page_count; i++) {
        if (!strcmp(pages[i].key, key)) {
            return &pages[i];
        }
    }
    return NULL;
}

static void ascii_ok(const char *s, size_t max, const char *what)
{
    size_t i, n = strlen(s);

    if (n >= max) {
        fprintf(stderr, "string too long (%s): %s\n", what, s);
        failures++;
    }
    for (i = 0; i < n; i++) {
        if (((unsigned char)s[i] < 0x20 && !(s[i] == '\n' && max == P4_SETTINGS_PAGE_DETAIL_MAX)) || (unsigned char)s[i] >= 0x7F) { /* only the detail body may carry LF */
            fprintf(stderr, "non-ASCII byte in %s\n", what);
            failures++;
            return;
        }
    }
}

typedef struct Snap {
    int count;
    char key[16][32], label[16][96], value[16][P4_SETTINGS_PAGE_VALUE_MAX], help[16][600];
    int kind[16];
    unsigned flags[16];
    int checked[16];
    char target[16][48];
} Snap;

static void snap(const P4SettingsPage *p, Snap *s)
{
    uint64_t rev = 0;
    int i;

    memset(s, 0, sizeof *s);
    s->count = p->count(p->userdata, &rev);
    CHECK(s->count > 0 && s->count <= 16);
    for (i = 0; i < s->count; i++) {
        P4SettingsPageRow r;

        CHECK(p->row(p->userdata, i, &r) == 0);
        CHECK(r.key != NULL && r.key[0] != '\0' && r.label != NULL);
        snprintf(s->key[i], sizeof s->key[i], "%s", r.key);
        snprintf(s->label[i], sizeof s->label[i], "%s", r.label);
        snprintf(s->value[i], sizeof s->value[i], "%s", r.value != NULL ? r.value : "");
        snprintf(s->help[i], sizeof s->help[i], "%s", r.help != NULL ? r.help : "");
        snprintf(s->target[i], sizeof s->target[i], "%s", r.target != NULL ? r.target : "");
        s->kind[i] = (int)r.kind;
        s->flags[i] = r.flags;
        s->checked[i] = r.checked;
        ascii_ok(r.label, P4_SETTINGS_PAGE_LABEL_MAX, "label");
        ascii_ok(s->value[i], P4_SETTINGS_PAGE_VALUE_MAX, "value");
        ascii_ok(s->help[i], P4_SETTINGS_PAGE_HELP_MAX, "help");
        CHECK(p->find(p->userdata, r.key) == i);
    }
    CHECK(p->row(p->userdata, s->count, &(P4SettingsPageRow){0}) == -1);
}

static int row_of(const Snap *s, const char *key)
{
    int i;

    for (i = 0; i < s->count; i++) {
        if (!strcmp(s->key[i], key)) {
            return i;
        }
    }
    return -1;
}

static void set_state(P4RaPageState state)
{
    memset(&info, 0, sizeof info);
    info.state = state;
    info.enabled = state != P4RA_STATE_OFF && state != P4RA_STATE_BLOCKED;
    info.blocked = state == P4RA_STATE_BLOCKED;
    info.revision++;
}

/* types `text` into a text-entry page the way the controller does: Left/Right on "Characters" and "Pick", then Add character */
static void type(P4SettingsPage *p, const char *text)
{
    for (; *text != '\0'; text++) {
        int guard;
        Snap s;

        for (guard = 0; guard < 8; guard++) {
            char want[8];
            int i;

            snap(p, &s);
            i = row_of(&s, "pick");
            snprintf(want, sizeof want, *text == ' ' ? "[space]" : "[%c]", *text);
            if (!strcmp(s.value[i], want)) {
                break;
            }
            /* walk the pick row first (a group has at most 33 characters); when it comes round without the character, change the group */
            {
                int steps;

                for (steps = 0; steps < 40; steps++) {
                    CHECK(p->adjust(p->userdata, "pick", 1) == 0);
                    snap(p, &s);
                    if (!strcmp(s.value[row_of(&s, "pick")], want)) {
                        break;
                    }
                }
                if (steps < 40) {
                    break;
                }
                CHECK(p->adjust(p->userdata, "group", 1) == 0);
            }
        }
        CHECK(guard < 8);
        CHECK(p->adjust(p->userdata, "add", 0) == 0);
    }
}

int main(void)
{
    P4SettingsPage *main_page, *user_page, *pass_page, *list_page;
    Snap s;
    int i;
    uint64_t rev0, rev1;
    char value[64];
    const char *body;

    set_state(P4RA_STATE_OFF);
    CHECK(p4ra_page_register() == 0 && p4ra_page_register() == 0);
    CHECK(page_count == 4 && entry_registered == 1);
    main_page = page_of("retroachievements");
    user_page = page_of("retroachievements.user");
    pass_page = page_of("retroachievements.pass");
    list_page = page_of("retroachievements.achievements");
    CHECK(main_page && user_page && pass_page && list_page);
    CHECK(list_page->detail != NULL && list_page->count == NULL);
    CHECK(!strcmp(entry.label, "RETROACHIEVEMENTS") && (entry.flags & P4_SETTINGS_ACTION));
    entry.adjust(0, entry.userdata);
    CHECK(!strcmp(opened_key, "retroachievements"));
    entry.format(value, sizeof value, entry.userdata);
    CHECK(!strcmp(value, "OPEN"));

    /* off: the switch, the boxes, Sign In disabled, the Casual line and the credit */
    CHECK(main_page->opened(main_page->userdata) == 0);
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Off"));
    CHECK(!strcmp(s.value[row_of(&s, "mode")], "Casual only") && strstr(s.help[row_of(&s, "mode")], "Casual") != NULL && strstr(s.help[row_of(&s, "mode")], "Hardcore is never used") != NULL);
    CHECK(row_of(&s, "enabled") >= 0 && s.kind[row_of(&s, "enabled")] == P4_SETTINGS_PAGE_TOGGLE && !s.checked[row_of(&s, "enabled")]);
    CHECK(row_of(&s, "user") >= 0 && row_of(&s, "pass") >= 0 && row_of(&s, "signin") >= 0 && row_of(&s, "signout") < 0 && row_of(&s, "list") < 0);
    CHECK(s.kind[row_of(&s, "user")] == P4_SETTINGS_PAGE_LINK && !strcmp(s.target[row_of(&s, "user")], "retroachievements.user"));
    CHECK(s.kind[row_of(&s, "pass")] == P4_SETTINGS_PAGE_LINK && !strcmp(s.target[row_of(&s, "pass")], "retroachievements.pass"));
    CHECK(s.flags[row_of(&s, "signin")] & P4_SETTINGS_PAGE_DISABLED);
    CHECK(!strcmp(s.label[row_of(&s, "credit")], "Powered by RetroAchievements") && !strcmp(s.help[row_of(&s, "credit")], P4RA_CREDIT));
    CHECK(!strcmp(s.label[row_of(&s, "site")], "retroachievements.org"));
    CHECK(!strcmp(s.value[row_of(&s, "user")], "(empty)") && !strcmp(s.value[row_of(&s, "pass")], "(empty)"));

    /* typing the user name: the group and the character move with Left/Right, Add puts it at the end; Delete and Clear */
    snap(user_page, &s);
    CHECK(s.count == 7 && !strcmp(s.label[0], "User name") && !strcmp(s.value[0], "(empty)"));
    CHECK(!strcmp(s.value[row_of(&s, "group")], "a-z") && !strcmp(s.value[row_of(&s, "pick")], "[a]"));
    CHECK(s.flags[row_of(&s, "delete")] & P4_SETTINGS_PAGE_DISABLED);
    type(user_page, "Tester_1");
    snap(user_page, &s);
    CHECK(!strcmp(s.value[0], "Tester_1"));
    CHECK(user_page->adjust(user_page->userdata, "delete", 0) == 0);
    snap(user_page, &s);
    CHECK(!strcmp(s.value[0], "Tester_"));
    type(user_page, "1");
    CHECK(user_page->adjust(user_page->userdata, "done", 0) == 0 && back_calls == 1);

    /* the password: shown only as stars; the sign-in row now enables */
    type(pass_page, "Pa$$ w0rd!");
    snap(pass_page, &s);
    CHECK(!strcmp(s.value[0], "**********"));
    for (i = 0; i < s.count; i++) {
        CHECK(strstr(s.value[i], "Pa$$") == NULL && strstr(s.help[i], "Pa$$") == NULL && strstr(s.label[i], "Pa$$") == NULL);
    }
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "user")], "Tester_1") && !strcmp(s.value[row_of(&s, "pass")], "**********"));
    CHECK(!(s.flags[row_of(&s, "signin")] & P4_SETTINGS_PAGE_DISABLED));
    for (i = 0; i < s.count; i++) {
        CHECK(strstr(s.value[i], "Pa$$") == NULL && strstr(s.help[i], "Pa$$") == NULL);
    }

    /* Sign In: the call gets the typed user name and password once; the password is gone from the page right after, the user name stays */
    signin_result = 0;
    CHECK(main_page->adjust(main_page->userdata, "signin", 0) == 0);
    CHECK(signin_calls == 1 && !strcmp(signin_user, "Tester_1") && !strcmp(signin_pass, "Pa$$ w0rd!"));
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "pass")], "(empty)") && !strcmp(s.value[row_of(&s, "user")], "Tester_1") && (s.flags[row_of(&s, "signin")] & P4_SETTINGS_PAGE_DISABLED));
    snap(pass_page, &s);
    CHECK(!strcmp(s.value[0], "(empty)"));

    /* a refused sign-in (the controls say no): the player is told */
    type(pass_page, "x");
    signin_result = -1;
    CHECK(main_page->adjust(main_page->userdata, "signin", 0) == -1 && signin_calls == 2);
    signin_result = 0;

    /* closing the page wipes a password that was typed and not used */
    type(pass_page, "secret");
    snap(pass_page, &s);
    CHECK(!strcmp(s.value[0], "******"));
    main_page->closed(main_page->userdata);
    snap(pass_page, &s);
    CHECK(!strcmp(s.value[0], "(empty)"));

    /* the states */
    set_state(P4RA_STATE_BLOCKED);
    snprintf(info.reason, sizeof info.reason, "RetroAchievements is off in Hard mode (it changes the game)");
    snprintf(info.reason_short, sizeof info.reason_short, "Off in Hard mode");
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Off in Hard mode") && strstr(s.help[row_of(&s, "status")], "Hard mode") != NULL);
    CHECK(row_of(&s, "enabled") < 0 && row_of(&s, "signin") < 0 && row_of(&s, "credit") >= 0);
    entry.format(value, sizeof value, entry.userdata);
    CHECK(!strcmp(value, "OFF"));

    set_state(P4RA_STATE_SIGNED_OUT);
    snprintf(info.failure, sizeof info.failure, "Invalid User/Password combination");
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Sign-in failed") && strstr(s.help[row_of(&s, "status")], "Invalid User/Password") != NULL);
    set_state(P4RA_STATE_SIGNED_OUT);
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Signed out") && s.checked[row_of(&s, "enabled")]);

    set_state(P4RA_STATE_SIGNING_IN);
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Signing in") && row_of(&s, "signin") < 0 && row_of(&s, "signout") < 0 && row_of(&s, "who") >= 0);

    set_state(P4RA_STATE_LOADING);
    snprintf(info.user, sizeof info.user, "Tester");
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Loading the set") && !strcmp(s.value[row_of(&s, "who")], "Tester") && row_of(&s, "signout") >= 0);

    set_state(P4RA_STATE_NO_SET);
    snprintf(info.user, sizeof info.user, "Tester");
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "No set for this copy") && row_of(&s, "list") >= 0 && (s.flags[row_of(&s, "list")] & P4_SETTINGS_PAGE_DISABLED));

    set_state(P4RA_STATE_ACTIVE);
    snprintf(info.user, sizeof info.user, "Tester");
    snprintf(info.game, sizeof info.game, "Shin Megami Tensei: Persona 4");
    info.achievements = 4;
    info.unlocked = 1;
    info.points = 32;
    info.points_unlocked = 2;
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Active") && strstr(s.help[row_of(&s, "status")], "1 of 4 achievements") != NULL && strstr(s.help[row_of(&s, "status")], "2 of 32 points") != NULL);
    CHECK(!strcmp(s.label[row_of(&s, "who")], "Signed in as") && !strcmp(s.value[row_of(&s, "who")], "Tester"));
    CHECK(row_of(&s, "signout") >= 0 && row_of(&s, "user") < 0 && row_of(&s, "pass") < 0);
    CHECK(!(s.flags[row_of(&s, "list")] & P4_SETTINGS_PAGE_DISABLED) && !strcmp(s.value[row_of(&s, "list")], "1 of 4") && !strcmp(s.target[row_of(&s, "list")], "retroachievements.achievements"));
    entry.format(value, sizeof value, entry.userdata);
    CHECK(!strcmp(value, "ON"));

    /* the switch and Sign Out */
    CHECK(main_page->adjust(main_page->userdata, "enabled", 0) == 0 && enabled_calls == 1 && last_enabled == 0);
    CHECK(!strcmp(message, "RetroAchievements off."));
    CHECK(main_page->adjust(main_page->userdata, "enabled", 0) == 0 && last_enabled == 1 && !strcmp(message, "RetroAchievements on."));
    CHECK(main_page->adjust(main_page->userdata, "signout", 0) == 0 && signout_calls == 1);
    snap(main_page, &s);
    CHECK(!strcmp(s.value[row_of(&s, "status")], "Signed out") && row_of(&s, "signin") >= 0);

    /* the achievements: every one, by group, Almost There then Locked then Unlocked, folded to the game's glyphs; the revision follows the player's progress */
    set_state(P4RA_STATE_ACTIVE);
    info.achievements = 4;
    info.unlocked = 1;
    snprintf(info.game, sizeof info.game, "Shin Megami Tensei: Persona 4");
    body = list_page->detail(list_page->userdata, &rev0);
    ascii_ok(body, P4_SETTINGS_PAGE_DETAIL_MAX, "detail");
    CHECK(strstr(body, "Shin Megami Tensei: Persona 4: 1 of 4 unlocked") != NULL);
    CHECK(strstr(body, "== Almost There ==") != NULL && strstr(body, "== Locked ==") != NULL && strstr(body, "== Unlocked ==") != NULL);
    CHECK(strstr(body, "== Almost There ==") < strstr(body, "== Locked ==") && strstr(body, "== Locked ==") < strstr(body, "== Unlocked =="));
    CHECK(strstr(body, "Nearly (5 pts) 8/10\n8 of 10 done") != NULL && strstr(body, "Locked one (10 pts)\nneeds doing") != NULL && strstr(body, "Done (2 pts)\nfinished") != NULL);
    CHECK(strstr(body, "Caf? ? locked (15 pts)") != NULL && strstr(body, "a tricky \"quoted\" one") != NULL);
    info.unlocked = 2;
    info.revision++;
    (void)list_page->detail(list_page->userdata, &rev1);
    CHECK(rev1 != rev0);

    p4ra_page_unregister_for_test();
    CHECK(page_count == 0);
    if (failures == 0) {
        printf("ra_page_test: ok\n");
    }
    return failures == 0 ? 0 : 1;
}
