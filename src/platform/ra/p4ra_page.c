/* The in-game Config's RETROACHIEVEMENTS page: see p4ra_page.h. Everything is a registered page of the game's own Config (settings_pages.h), so it is drawn and navigated
 * like the rest of Config: with the controller alone. Text (user name, password) is entered a character at a time: pick a group of characters (a-z, A-Z, 0-9, symbols),
 * pick a character with Left/Right, add it. The password is shown as stars, is used by the one Sign In request and is cleared right after it (and when the page closes). */
#include "p4ra_page.h"

#include <stdio.h>
#include <string.h>

#include "p4pc/settings.h"
#include "p4pc/settings_pages.h"
#include "p4ra_ctl.h"

#define KEY_MAIN "retroachievements"
#define KEY_LIST "retroachievements.achievements"
#define KEY_USER "retroachievements.user"
#define KEY_PASS "retroachievements.pass"
#define USER_MAX 40
#define PASS_MAX 100
#define DETAIL_MAX 30000

/* ---- the text being typed ---- */

static const char *const kGroups[] = {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0123456789", " !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"};
static const char *const kGroupNames[] = {"a-z", "A-Z", "0-9", "Symbols"};
#define GROUPS 4

typedef struct Field {
    char text[PASS_MAX + 1];
    size_t max;
    int secret;
    int group, index;
    const char *what; /* "User name" / "Password" */
} Field;

static Field sUser = {"", USER_MAX, 0, 0, 0, "User name"};
static Field sPass = {"", PASS_MAX, 1, 0, 0, "Password"};
static unsigned sRev;       /* bumped on every change of the typed text or the cursor */
static int sRegistered;

static void bump(void)
{
    sRev++;
}

static void wipe(Field *f)
{
    memset(f->text, 0, sizeof f->text);
    f->group = f->index = 0;
    bump();
}

/* ---- text helpers (everything shown is the game's ASCII glyphs) ---- */

static void fold(char *out, size_t cap, const char *in)
{
    size_t n = 0;

    for (; *in != '\0' && n + 1 < cap; in++) {
        unsigned char c = (unsigned char)*in;

        if (c >= 0x80 && (c & 0xC0) == 0x80) {
            continue;
        }
        out[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    out[n] = '\0';
}

/* the end of `text` that fits a value pill: "...tail" when it is longer than `room` */
static void tail_of(char *out, size_t cap, const char *text, size_t room)
{
    size_t len = strlen(text);

    if (len <= room) {
        snprintf(out, cap, "%s", text);
    } else {
        snprintf(out, cap, "...%s", text + len - (room - 3));
    }
}

static void shown(const Field *f, char *out, size_t cap)
{
    if (f->text[0] == '\0') {
        snprintf(out, cap, "(empty)");
    } else if (f->secret) {
        size_t n = strlen(f->text), i;

        if (n > 24) {
            n = 24;
        }
        for (i = 0; i < n && i + 1 < cap; i++) {
            out[i] = '*';
        }
        out[i] = '\0';
    } else {
        tail_of(out, cap, f->text, 24);
    }
}

/* ---- the main page ---- */

typedef struct Row {
    const char *key, *label;
    P4SettingsPageRowKind kind;
    unsigned flags;
    int checked;
    const char *target;
} Row;

enum { MAX_ROWS = 12 };

static P4RaPageInfo sInfo;
static Row sRows[MAX_ROWS];
static int sRowCount;

static const char *state_value(const P4RaPageInfo *i)
{
    if (i->failure[0] != '\0' && (i->state == P4RA_STATE_SIGNED_OUT || i->state == P4RA_STATE_OFF)) {
        return "Sign-in failed";
    }
    switch (i->state) {
    case P4RA_STATE_OFF:
        return "Off";
    case P4RA_STATE_BLOCKED:
        return i->reason_short[0] != '\0' ? i->reason_short : "Off for this run";
    case P4RA_STATE_SIGNED_OUT:
        return "Signed out";
    case P4RA_STATE_SIGNING_IN:
        return "Signing in";
    case P4RA_STATE_SIGNED_IN:
        return "Signed in";
    case P4RA_STATE_LOADING:
        return "Loading the set";
    case P4RA_STATE_ACTIVE:
        return "Active";
    case P4RA_STATE_NO_SET:
        return "No set for this copy";
    }
    return "";
}

static void add(const char *key, const char *label, P4SettingsPageRowKind kind, unsigned flags, int checked, const char *target)
{
    Row *r;

    if (sRowCount >= MAX_ROWS) {
        return;
    }
    r = &sRows[sRowCount++];
    r->key = key;
    r->label = label;
    r->kind = kind;
    r->flags = flags;
    r->checked = checked;
    r->target = target;
}

static void build(void)
{
    const P4RaPageInfo *i;

    p4ra_ctl_info(&sInfo);
    i = &sInfo;
    sRowCount = 0;
    add("status", "Status", P4_SETTINGS_PAGE_INFO, 0, 0, NULL);
    add("mode", "Mode", P4_SETTINGS_PAGE_INFO, 0, 0, NULL);
    if (i->state != P4RA_STATE_BLOCKED) {
        add("enabled", "RetroAchievements", P4_SETTINGS_PAGE_TOGGLE, 0, i->enabled, NULL);
    }
    switch (i->state) {
    case P4RA_STATE_SIGNING_IN:
        add("who", "Signing in as", P4_SETTINGS_PAGE_INFO, 0, 0, NULL);
        break;
    case P4RA_STATE_SIGNED_IN:
    case P4RA_STATE_LOADING:
    case P4RA_STATE_ACTIVE:
    case P4RA_STATE_NO_SET:
        add("who", "Signed in as", P4_SETTINGS_PAGE_INFO, 0, 0, NULL);
        add("signout", "Sign Out", P4_SETTINGS_PAGE_ACTION, 0, 0, NULL);
        break;
    case P4RA_STATE_BLOCKED:
        break;
    default:
        add("user", "User name", P4_SETTINGS_PAGE_LINK, 0, 0, KEY_USER);
        add("pass", "Password", P4_SETTINGS_PAGE_LINK, 0, 0, KEY_PASS);
        add("signin", "Sign In", P4_SETTINGS_PAGE_ACTION, (sUser.text[0] != '\0' && sPass.text[0] != '\0') ? 0 : P4_SETTINGS_PAGE_DISABLED, 0, NULL);
        break;
    }
    if (i->state == P4RA_STATE_ACTIVE || i->state == P4RA_STATE_NO_SET || i->state == P4RA_STATE_LOADING) {
        add("list", "Achievements", P4_SETTINGS_PAGE_LINK, i->state == P4RA_STATE_ACTIVE && i->achievements > 0 ? 0 : P4_SETTINGS_PAGE_DISABLED, 0, KEY_LIST);
    }
    add("credit", "Powered by RetroAchievements", P4_SETTINGS_PAGE_INFO, 0, 0, NULL);
    add("site", "retroachievements.org", P4_SETTINGS_PAGE_INFO, 0, 0, NULL);
}

static int main_count(void *userdata, uint64_t *revision)
{
    (void)userdata;
    build();
    *revision = (uint64_t)sInfo.revision * 1000003u + sRev;
    return sRowCount;
}

static int main_find(void *userdata, const char *key)
{
    int k;

    (void)userdata;
    for (k = 0; k < sRowCount; k++) {
        if (strcmp(sRows[k].key, key) == 0) {
            return k;
        }
    }
    return -1;
}

static int main_row(void *userdata, int index, P4SettingsPageRow *out)
{
    static char value[P4_SETTINGS_PAGE_VALUE_MAX];
    static char help[P4_SETTINGS_PAGE_HELP_MAX];
    const Row *r;

    (void)userdata;
    if (index < 0 || index >= sRowCount) {
        return -1;
    }
    r = &sRows[index];
    memset(out, 0, sizeof *out);
    value[0] = help[0] = '\0';
    out->key = r->key;
    out->label = r->label;
    out->kind = r->kind;
    out->flags = r->flags;
    out->checked = r->checked;
    out->target = r->target;
    out->value = value;
    out->help = help;
    if (strcmp(r->key, "status") == 0) {
        snprintf(value, sizeof value, "%s", state_value(&sInfo));
        if (sInfo.failure[0] != '\0' && (sInfo.state == P4RA_STATE_SIGNED_OUT || sInfo.state == P4RA_STATE_OFF)) {
            char why[160];

            fold(why, sizeof why, sInfo.failure);
            snprintf(help, sizeof help, "Sign-in failed: %s", why);
        } else if (sInfo.state == P4RA_STATE_BLOCKED) {
            char why[160];

            fold(why, sizeof why, sInfo.reason);
            snprintf(help, sizeof help, "%s", why);
        } else if (sInfo.state == P4RA_STATE_ACTIVE) {
            char game[96];

            fold(game, sizeof game, sInfo.game);
            snprintf(help, sizeof help, "%s: %u of %u achievements unlocked, %u of %u points (casual).", game, sInfo.unlocked, sInfo.achievements, sInfo.points_unlocked, sInfo.points);
        } else if (sInfo.state == P4RA_STATE_NO_SET) {
            snprintf(help, sizeof help, "RetroAchievements has no achievement set for this copy of the disc, or it could not be loaded.");
        } else if (sInfo.state == P4RA_STATE_OFF) {
            snprintf(help, sizeof help, "Sign in below, or turn RetroAchievements on.");
        } else {
            snprintf(help, sizeof help, "Achievements are reported to retroachievements.org while you play.");
        }
    } else if (strcmp(r->key, "mode") == 0) {
        snprintf(value, sizeof value, "Casual only");
        snprintf(help, sizeof help, "Achievements are earned in Casual (softcore) mode only. Hardcore is never used. The game's own achievement set is used as it is.");
    } else if (strcmp(r->key, "enabled") == 0) {
        snprintf(help, sizeof help, "On: the game reports your achievements to RetroAchievements. It stays off while mods that change the game, Hard mode or Golden mode are on.");
    } else if (strcmp(r->key, "who") == 0) {
        fold(value, sizeof value, sInfo.user[0] != '\0' ? sInfo.user : sUser.text);
        snprintf(help, sizeof help, "Your RetroAchievements account.");
    } else if (strcmp(r->key, "signout") == 0) {
        snprintf(help, sizeof help, "Signs out and forgets the stored sign-in on this device.");
    } else if (strcmp(r->key, "user") == 0) {
        shown(&sUser, value, sizeof value);
        snprintf(help, sizeof help, "Your RetroAchievements user name. Choose it to type it with the controller.");
    } else if (strcmp(r->key, "pass") == 0) {
        shown(&sPass, value, sizeof value);
        snprintf(help, sizeof help, "Your password is sent once to retroachievements.org to sign in. It is never stored: only the token the site returns is kept.");
    } else if (strcmp(r->key, "signin") == 0) {
        snprintf(help, sizeof help, "Signs in with the user name and password above. Your password is cleared right after.");
    } else if (strcmp(r->key, "list") == 0) {
        snprintf(value, sizeof value, "%u of %u", sInfo.unlocked, sInfo.achievements);
        snprintf(help, sizeof help, "Every achievement of the set, by group: Almost There, Locked, Unlocked.");
    } else if (strcmp(r->key, "credit") == 0) {
        snprintf(help, sizeof help, "%s", P4RA_CREDIT);
    } else if (strcmp(r->key, "site") == 0) {
        snprintf(help, sizeof help, "%s", P4RA_CREDIT);
    }
    return 0;
}

static int main_adjust(void *userdata, const char *key, int direction)
{
    (void)userdata;
    (void)direction;
    if (strcmp(key, "enabled") == 0) {
        P4RaPageInfo i;

        p4ra_ctl_info(&i);
        if (p4ra_ctl_set_enabled(!i.enabled) != 0) {
            p4_settings_message(i.blocked ? "RetroAchievements is off for this run." : "Could not change the setting.");
            return -1;
        }
        p4_settings_message(i.enabled ? "RetroAchievements off." : "RetroAchievements on.");
        return 0;
    }
    if (strcmp(key, "signin") == 0) {
        const int rc = p4ra_ctl_sign_in(sUser.text, sPass.text);

        wipe(&sPass); /* the password lived for exactly this call */
        if (rc != 0) {
            p4_settings_message("Enter a user name and a password first.");
            return -1;
        }
        p4_settings_message("Signing in...");
        return 0;
    }
    if (strcmp(key, "signout") == 0) {
        p4ra_ctl_sign_out();
        wipe(&sPass);
        p4_settings_message("Signed out.");
        return 0;
    }
    return -1; /* links open their pages through the native layer */
}

static int main_opened(void *userdata)
{
    (void)userdata;
    if (sUser.text[0] == '\0') {
        fold(sUser.text, sizeof sUser.text, p4ra_ctl_saved_user());
        bump();
    }
    return 0;
}

static void main_closed(void *userdata)
{
    (void)userdata;
    wipe(&sPass); /* leaving the page: a password that was typed and not used is not kept either */
}

/* ---- the text entry pages ---- */

enum { T_TEXT, T_GROUP, T_PICK, T_ADD, T_DELETE, T_CLEAR, T_DONE, T_COUNT };
static const char *const kTextKeys[T_COUNT] = {"text", "group", "pick", "add", "delete", "clear", "done"};

static int text_count(void *userdata, uint64_t *revision)
{
    (void)userdata;
    *revision = sRev;
    return T_COUNT;
}

static int text_find(void *userdata, const char *key)
{
    int k;

    (void)userdata;
    for (k = 0; k < T_COUNT; k++) {
        if (strcmp(kTextKeys[k], key) == 0) {
            return k;
        }
    }
    return -1;
}

static char current_char(const Field *f)
{
    return kGroups[f->group][f->index];
}

static int text_row(void *userdata, int index, P4SettingsPageRow *out)
{
    static char label[64], value[P4_SETTINGS_PAGE_VALUE_MAX], help[512];
    Field *f = (Field *)userdata;
    const size_t len = strlen(f->text);

    if (index < 0 || index >= T_COUNT) {
        return -1;
    }
    memset(out, 0, sizeof *out);
    out->key = kTextKeys[index];
    out->label = label;
    out->value = value;
    out->help = help;
    value[0] = help[0] = '\0';
    switch (index) {
    case T_TEXT:
        out->kind = P4_SETTINGS_PAGE_INFO;
        snprintf(label, sizeof label, "%s", f->what);
        shown(f, value, sizeof value);
        snprintf(help, sizeof help, "%u of %u characters.%s", (unsigned)len, (unsigned)f->max, f->secret ? " Shown as stars." : "");
        break;
    case T_GROUP:
        out->kind = P4_SETTINGS_PAGE_VALUE;
        snprintf(label, sizeof label, "Characters");
        snprintf(value, sizeof value, "%s", kGroupNames[f->group]);
        snprintf(help, sizeof help, "Left and Right choose the kind of character: a-z, A-Z, 0-9, symbols.");
        break;
    case T_PICK: {
        const char c = current_char(f);

        out->kind = P4_SETTINGS_PAGE_VALUE;
        snprintf(label, sizeof label, "Pick");
        if (c == ' ') {
            snprintf(value, sizeof value, "[space]");
        } else {
            snprintf(value, sizeof value, "[%c]", c);
        }
        snprintf(help, sizeof help, "Left and Right choose the character, Add character puts it at the end.");
        break;
    }
    case T_ADD:
        out->kind = P4_SETTINGS_PAGE_ACTION;
        snprintf(label, sizeof label, "Add character");
        out->flags = len < f->max ? 0 : P4_SETTINGS_PAGE_DISABLED;
        snprintf(help, sizeof help, "Adds the picked character at the end of the %s.", f->secret ? "password" : "user name");
        break;
    case T_DELETE:
        out->kind = P4_SETTINGS_PAGE_ACTION;
        snprintf(label, sizeof label, "Delete last character");
        out->flags = len > 0 ? 0 : P4_SETTINGS_PAGE_DISABLED;
        break;
    case T_CLEAR:
        out->kind = P4_SETTINGS_PAGE_ACTION;
        snprintf(label, sizeof label, "Clear");
        out->flags = len > 0 ? 0 : P4_SETTINGS_PAGE_DISABLED;
        break;
    case T_DONE:
        out->kind = P4_SETTINGS_PAGE_ACTION;
        snprintf(label, sizeof label, "Done");
        snprintf(help, sizeof help, "Back to RetroAchievements.");
        break;
    }
    return 0;
}

static int text_adjust(void *userdata, const char *key, int direction)
{
    Field *f = (Field *)userdata;
    const int k = text_find(NULL, key);
    size_t len = strlen(f->text);

    switch (k) {
    case T_GROUP:
        f->group = (f->group + (direction >= 0 ? 1 : GROUPS - 1)) % GROUPS;
        f->index = 0;
        break;
    case T_PICK: {
        const int n = (int)strlen(kGroups[f->group]);

        if (direction == 0) {
            goto add_char; /* a confirm on the character adds it */
        }
        f->index = (f->index + (direction > 0 ? 1 : n - 1)) % n;
        break;
    }
    case T_ADD:
    add_char:
        if (len < f->max) {
            f->text[len] = current_char(f);
            f->text[len + 1] = '\0';
        } else {
            p4_settings_message("That is the longest it can be.");
        }
        break;
    case T_DELETE:
        if (len > 0) {
            f->text[len - 1] = '\0';
        }
        break;
    case T_CLEAR:
        memset(f->text, 0, sizeof f->text);
        break;
    case T_DONE:
        bump();
        return p4_settings_page_back() == 0 ? 0 : -1;
    default:
        return -1;
    }
    bump();
    return 0;
}

/* ---- the achievements (a long read-only page) ---- */

static char sDetail[DETAIL_MAX + 1];
static size_t sDetailLen;
static char sLastGroup[16];

static void detail_add(const char *text)
{
    size_t n = strlen(text);

    if (sDetailLen + n + 1 >= DETAIL_MAX) {
        return;
    }
    memcpy(sDetail + sDetailLen, text, n);
    sDetailLen += n;
    sDetail[sDetailLen] = '\0';
}

static void list_cb(const P4RaAchievement *a, void *user)
{
    char title[200], desc[320], line[560];

    (void)user;
    if (strcmp(sLastGroup, a->group) != 0) {
        snprintf(sLastGroup, sizeof sLastGroup, "%s", a->group);
        snprintf(line, sizeof line, "%s== %s ==", sDetailLen > 0 ? "\n" : "", a->group);
        detail_add(line);
    }
    fold(title, sizeof title, a->title);
    fold(desc, sizeof desc, a->description);
    if (a->progress != NULL && a->progress[0] != '\0' && !a->unlocked) {
        snprintf(line, sizeof line, "\n%s (%u pts) %s\n%s", title, a->points, a->progress, desc);
    } else {
        snprintf(line, sizeof line, "\n%s (%u pts)\n%s", title, a->points, desc);
    }
    detail_add(line);
}

static const char *list_detail(void *userdata, uint64_t *revision)
{
    P4RaPageInfo i;
    char game[96], head[200];

    (void)userdata;
    p4ra_ctl_info(&i);
    *revision = i.revision;
    sDetailLen = 0;
    sDetail[0] = '\0';
    sLastGroup[0] = '\0';
    fold(game, sizeof game, i.game);
    snprintf(head, sizeof head, "%s: %u of %u unlocked, %u of %u points (casual)", game[0] != '\0' ? game : "RetroAchievements", i.unlocked, i.achievements, i.points_unlocked, i.points);
    detail_add(head);
    if (p4ra_ctl_list(list_cb, NULL) == 0) {
        detail_add("\nNo achievements to show.");
    }
    return sDetail;
}

/* ---- the root row ---- */

static void root_format(char *value, size_t capacity, void *unused)
{
    P4RaPageInfo i;

    (void)unused;
    p4ra_ctl_info(&i);
    if (capacity > 0) {
        snprintf(value, capacity, "%s", (i.state == P4RA_STATE_ACTIVE || i.state == P4RA_STATE_LOADING || i.state == P4RA_STATE_SIGNED_IN) ? "ON" : i.state == P4RA_STATE_BLOCKED ? "OFF" : "OPEN");
    }
}

static void root_adjust(int direction, void *unused)
{
    (void)unused;
    if (direction == 0 && p4_settings_page_open(KEY_MAIN) != 0) {
        p4_settings_message("Cannot open RETROACHIEVEMENTS.");
    }
}

int p4ra_page_register(void)
{
    static const P4SettingsPage pages[] = {
        {.key = KEY_MAIN, .title = "RETROACHIEVEMENTS", .count = main_count, .row = main_row, .find = main_find, .adjust = main_adjust, .opened = main_opened, .closed = main_closed},
        {.key = KEY_LIST, .title = "ACHIEVEMENTS", .detail = list_detail},
        {.key = KEY_USER, .title = "USER NAME", .userdata = &sUser, .count = text_count, .row = text_row, .find = text_find, .adjust = text_adjust},
        {.key = KEY_PASS, .title = "PASSWORD", .userdata = &sPass, .count = text_count, .row = text_row, .find = text_find, .adjust = text_adjust},
    };
    static const P4SettingsEntry entry = {.label = "RETROACHIEVEMENTS", .format = root_format, .adjust = root_adjust, .flags = P4_SETTINGS_ACTION,
                                          .description = "Achievements in Casual mode (retroachievements.org)."};
    size_t k;

    if (sRegistered) {
        return 0;
    }
    for (k = 0; k < sizeof pages / sizeof pages[0]; k++) {
        if (p4_settings_page_register(&pages[k]) != 0) {
            while (k > 0) {
                p4_settings_page_unregister(pages[--k].key);
            }
            return -1;
        }
    }
    if (p4_settings_register(&entry) != 0) {
        for (k = 0; k < sizeof pages / sizeof pages[0]; k++) {
            p4_settings_page_unregister(pages[k].key);
        }
        return -1;
    }
    sRegistered = 1;
    return 0;
}

void p4ra_page_unregister_for_test(void)
{
    if (sRegistered) {
        p4_settings_page_unregister(KEY_MAIN);
        p4_settings_page_unregister(KEY_LIST);
        p4_settings_page_unregister(KEY_USER);
        p4_settings_page_unregister(KEY_PASS);
    }
    sRegistered = 0;
    wipe(&sUser);
    wipe(&sPass);
}
