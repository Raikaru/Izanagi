/* RetroAchievements, Casual mode (docs/platform/retroachievements.md): the whole client against a fake server and a synthetic PS2 disc, no network.
 *
 * What it proves, with the real rcheevos and the real guest block:
 *   - the client is created and stays in Casual mode (hardcore 0 after create, login, load, even if something switches it on), every request carries the
 *     Izanagi User-Agent with the rcheevos clause, startsession and awardachievement say h=0;
 *   - the disc hash is rcheevos' PS2 hash of a synthetic ISO9660 image (MD5 of "SLUS_217.82" + the executable's bytes), checked against a value computed
 *     outside this program, and the set of that hash is loaded;
 *   - rcheevos reads the guest block at PS2 addresses: byte, word and hit-count conditions on System RAM addresses trigger (twice per tick: 120 evaluations
 *     are 60 ticks), a sub-tick update evaluates nothing, and reads of the kernel area, the scratchpad and past the top of RAM are refused and counted;
 *   - the password never reaches a log line; a wrong password fails cleanly;
 *   - the gate refuses every row of its matrix, and a package is "cosmetic only" exactly when its claims say so; the toast text is folded to the game's glyphs and shown
 *     for 5 s through the overlay, the progress and challenge indicators sit in the corners until their hide events;
 *   - every rc_client event kind a game has to show reaches the notice sink (signed in, sign-in failed, sign in again, game ready "N of M ... (casual)", game not found
 *     once, unlock, set completed, progress show/hide, challenge show/hide, server error, offline, back online);
 *   - an unlock earned while the server is unreachable is kept, retried on the idle path, sent exactly once with h=0 when the server is back (rcheevos' queue);
 *   - rc_client_reset starts hit counts again; the achievement list groups every achievement of the set (Almost There / Locked / Unlocked). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#include "guest_test.h"
#include "p4pc/packages.h"
#include "p4pc/ui_overlay.h"
#include "rc_client.h"
#include "../src/platform/ra/p4ra_core.h"
#include "../src/platform/ra/p4ra_gate.h"
#include "../src/platform/ra/p4ra_ui.h"

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "ra_test: %s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);        \
            exit(1);                                                                                 \
        }                                                                                            \
    } while (0)

#define ISO_NAME "ra_test_disc.iso"
#define ELF_SIZE 6000
#define ELF_HASH "9caa6e2d53d4ba5c087bbef334047b46" /* md5("SLUS_217.82" + the bytes below), computed with hashlib */
#define GAME_ID 3030

/* ---- the overlay, as a recorder -------------------------------------------------------------------------------------------------------------- */
#define OV_MAX 64
static int overlay_live, overlay_added, overlay_removed;
static char overlay_text[OV_MAX][P4_UI_OVERLAY_TEXT_MAX];
static int overlay_on[OV_MAX], overlay_align[OV_MAX];
static float overlay_scale[OV_MAX];
int p4_ui_overlay_add(uint32_t owner, const P4UiOverlayItem *item)
{
    CHECK(owner == P4RA_UI_OWNER);
    CHECK(item->kind == P4_UI_ITEM_TEXT && item->context == P4_UI_CONTEXT_SCREEN);
    CHECK(overlay_added < OV_MAX);
    CHECK(overlay_live < 4); /* the overlay allows four text runs per context */
    strcpy(overlay_text[overlay_added], item->text);
    overlay_on[overlay_added] = 1;
    overlay_align[overlay_added] = item->align;
    overlay_scale[overlay_added] = item->scale;
    overlay_live++;
    return overlay_added++;
}
int p4_ui_overlay_remove(uint32_t owner, int handle)
{
    (void)owner;
    CHECK(handle >= 0 && handle < overlay_added && overlay_on[handle]);
    overlay_on[handle] = 0;
    overlay_live--;
    overlay_removed++;
    return 0;
}
void p4_ui_overlay_release_owner(uint32_t owner)
{
    (void)owner;
    memset(overlay_on, 0, sizeof overlay_on);
    overlay_live = 0;
}

/* The game services' overlay draw seam (src/platform/mods/game_services.c): it is hooked by p4_mod_services_prepare and switched by p4_mod_hud_status_changed, which
 * reads the overlay's item counts. A native overlay user must tell it: RetroAchievements' toasts were never drawn for a player with no mod because nobody did. */
static int services_prepared, status_calls, status_rows;
void p4_mod_services_prepare(void) { services_prepared++; }
void p4_mod_hud_status_changed(void)
{
    status_calls++;
    status_rows = overlay_live;
}

/* ---- the disc ---------------------------------------------------------------------------------------------------------------------------------- */
static unsigned char elf_bytes[ELF_SIZE];

static void put_both32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
    p[4] = (unsigned char)(v >> 24);
    p[5] = (unsigned char)(v >> 16);
    p[6] = (unsigned char)(v >> 8);
    p[7] = (unsigned char)v;
}

static size_t dir_record(unsigned char *p, uint32_t lba, uint32_t size, int directory, const char *name, size_t name_len)
{
    size_t length = 33 + name_len;

    if (length & 1) {
        length++;
    }
    memset(p, 0, length);
    p[0] = (unsigned char)length;
    put_both32(p + 2, lba);
    put_both32(p + 10, size);
    p[25] = directory ? 2 : 0;
    p[28] = 1;
    p[31] = 1;
    p[32] = (unsigned char)name_len;
    memcpy(p + 33, name, name_len);
    return length;
}

static void write_disc(void)
{
    static unsigned char image[23 * 2048];
    static const char cnf[] = "BOOT2 = cdrom0:\\SLUS_217.82;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n";
    unsigned char *pvd = image + 16 * 2048, *root = image + 18 * 2048;
    size_t at = 0;
    FILE *f;
    int i;

    memset(image, 0, sizeof image);
    pvd[0] = 1;
    memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    dir_record(pvd + 156, 18, 2048, 1, "\0", 1);
    memset(image + 17 * 2048, 0, 2048);
    image[17 * 2048] = 255;
    memcpy(image + 17 * 2048 + 1, "CD001", 5);
    image[17 * 2048 + 6] = 1;
    at += dir_record(root + at, 18, 2048, 1, "\0", 1);
    at += dir_record(root + at, 18, 2048, 1, "\1", 1);
    at += dir_record(root + at, 19, (uint32_t)strlen(cnf), 0, "SYSTEM.CNF;1", 12);
    at += dir_record(root + at, 20, ELF_SIZE, 0, "SLUS_217.82;1", 13);
    memcpy(image + 19 * 2048, cnf, strlen(cnf));
    elf_bytes[0] = 0x7f;
    elf_bytes[1] = 'E';
    elf_bytes[2] = 'L';
    elf_bytes[3] = 'F';
    for (i = 4; i < ELF_SIZE; i++) {
        elf_bytes[i] = (unsigned char)(i * 31 + 7);
    }
    memcpy(image + 20 * 2048, elf_bytes, ELF_SIZE);
    f = fopen(ISO_NAME, "wb");
    CHECK(f != NULL);
    CHECK(fwrite(image, 1, sizeof image, f) == sizeof image);
    fclose(f);
}

/* ---- the fake server --------------------------------------------------------------------------------------------------------------------------- */
#define MAX_DONE 64
typedef struct Done {
    uint32_t id;
    int status;
    char body[8192];
} Done;
static Done done_queue[MAX_DONE];
static int done_count;
static char seen_requests[64][512];
static int seen_count;
static char hash_seen[40];
static int fail_next_login;
static char agent_seen[200];
static int agent_ok = 1;
static int awards, award_h0 = 1;
static int started, start_h0 = 1;
static int logs_leak;
static int server_down;          /* every request fails to connect (status 0) */
static int award_attempts;       /* awardachievement requests the server saw, including refused ones */
static int award_ok;             /* the ones it answered */
static char award_ids[16][16];
static uint64_t fake_ms = 1000000;
static int award_refuse;         /* awardachievement is answered with a server error that is not retried */
static int tiny_set;             /* the set has the one achievement 7001 (and says nothing remains after it) */
static int bad_token;            /* a token login is refused as expired */
static char secret1[] = "Pa$$w0rd!x"; /* the password this test types */
static const char *const kPassword = "Pa$$w0rd!x";
static const char *const kToken = "TOKEN4TEST123";

static const char *param(const char *post, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    const char *p = post;

    out[0] = '\0';
    while (p != NULL && *p != '\0') {
        if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
            size_t n = 0;

            p += kl + 1;
            while (p[n] != '\0' && p[n] != '&' && n + 1 < cap) {
                out[n] = p[n];
                n++;
            }
            out[n] = '\0';
            return out;
        }
        p = strchr(p, '&');
        if (p != NULL) {
            p++;
        }
    }
    return NULL;
}

static const char kPatch[] =
    "{\"Success\":true,\"GameId\":3030,\"Title\":\"Shin Megami Tensei: Persona 4\",\"ConsoleId\":21,"
    "\"ImageIconUrl\":\"http://server/Images/114749.png\",\"RichPresenceGameId\":3030,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":1111,\"GameId\":3030,\"Title\":null,\"Type\":\"core\",\"ImageIconUrl\":\"http://server/Images/114749.png\","
    "\"Achievements\":["
    "{\"ID\":7001,\"Title\":\"Byte one\",\"Description\":\"a byte is 5\",\"Flags\":3,\"Points\":5,\"MemAddr\":\"0xH00200000=5\",\"Author\":\"x\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":7002,\"Title\":\"Word two\",\"Description\":\"a word is 4660\",\"Flags\":3,\"Points\":10,\"MemAddr\":\"0x 00300004=4660\",\"Author\":\"x\",\"BadgeName\":\"00002\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":7003,\"Title\":\"Hits three\",\"Description\":\"60 ticks\",\"Flags\":3,\"Points\":2,\"MemAddr\":\"0xH00200010=3.120.\",\"Author\":\"x\",\"BadgeName\":\"00003\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":7004,\"Title\":\"Kernel peek\",\"Description\":\"reads the kernel area\",\"Flags\":3,\"Points\":1,\"MemAddr\":\"0xH00000010=1\",\"Author\":\"x\",\"BadgeName\":\"00004\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":7005,\"Title\":\"Counting\",\"Description\":\"a byte reaches 10\",\"Flags\":3,\"Points\":3,\"MemAddr\":\"M:0xH00200020>=10\",\"Author\":\"x\",\"BadgeName\":\"00005\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":7006,\"Title\":\"Primed\",\"Description\":\"two bytes\",\"Flags\":3,\"Points\":4,\"MemAddr\":\"0xH00200030=1_T:0xH00200031=1\",\"Author\":\"x\",\"BadgeName\":\"00006\",\"Created\":1,\"Modified\":1}"
    "],\"Leaderboards\":[]}]}";

static const char kPatchTiny[] =
    "{\"Success\":true,\"GameId\":3030,\"Title\":\"Shin Megami Tensei: Persona 4\",\"ConsoleId\":21,"
    "\"ImageIconUrl\":\"http://server/Images/114749.png\",\"RichPresenceGameId\":3030,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":1111,\"GameId\":3030,\"Title\":null,\"Type\":\"core\",\"ImageIconUrl\":\"http://server/Images/114749.png\","
    "\"Achievements\":["
    "{\"ID\":7001,\"Title\":\"Byte one\",\"Description\":\"a byte is 5\",\"Flags\":3,\"Points\":5,\"MemAddr\":\"0xH00200000=5\",\"Author\":\"x\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1}"
    "],\"Leaderboards\":[]}]}";

static void respond(uint32_t id, int status, const char *body)
{
    CHECK(done_count < MAX_DONE);
    done_queue[done_count].id = id;
    done_queue[done_count].status = status;
    snprintf(done_queue[done_count].body, sizeof done_queue[done_count].body, "%s", body);
    done_count++;
}

static int fake_submit(void *user, uint32_t id, const char *url, const char *post, const char *type, const char *agent)
{
    char r[40], v[80];

    (void)user;
    (void)type;
    CHECK(strstr(url, "dorequest.php") != NULL);
    CHECK(post != NULL);
    snprintf(agent_seen, sizeof agent_seen, "%s", agent);
    if (strncmp(agent, "Izanagi/test (host) rcheevos/", 29) != 0) {
        agent_ok = 0;
    }
    if (seen_count < 64) {
        snprintf(seen_requests[seen_count++], sizeof seen_requests[0], "%s", post);
    }
    CHECK(param(post, "r", r, sizeof r) != NULL);
    if (!strcmp(r, "awardachievement")) {
        award_attempts++;
    }
    if (server_down) {
        respond(id, 0, "");
        return 0;
    }
    if (!strcmp(r, "login2")) {
        char p[80];

        if (param(post, "p", p, sizeof p) != NULL) { /* password login: "Pa%24%24w0rd%21x" */
            if (fail_next_login || strstr(p, "Pa%24%24w0rd%21x") == NULL) {
                respond(id, 200, "{\"Success\":false,\"Error\":\"Invalid User/Password combination. Please try again\",\"Code\":\"invalid_credentials\",\"Status\":401}");
            } else {
                respond(id, 200, "{\"Success\":true,\"User\":\"Tester\",\"DisplayName\":\"Tester\",\"Token\":\"TOKEN4TEST123\",\"Score\":10,\"SoftcoreScore\":5,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}");
            }
        } else {
            CHECK(param(post, "t", v, sizeof v) != NULL);
            if (bad_token || strcmp(v, kToken) != 0) {
                respond(id, 200, "{\"Success\":false,\"Error\":\"The token has expired\",\"Code\":\"expired_token\",\"Status\":401}");
                return 0;
            }
            respond(id, 200, "{\"Success\":true,\"User\":\"Tester\",\"DisplayName\":\"Tester\",\"Token\":\"TOKEN4TEST123\",\"Score\":10,\"SoftcoreScore\":5,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}");
        }
    } else if (!strcmp(r, "achievementsets") || !strcmp(r, "patch")) {
        CHECK(param(post, "m", hash_seen, sizeof hash_seen) != NULL);
        respond(id, 200, !strcmp(hash_seen, ELF_HASH) ? (tiny_set ? kPatchTiny : kPatch) : "{\"Success\":false,\"Error\":\"Unknown game\",\"Code\":\"not_found\",\"Status\":404}");
    } else if (!strcmp(r, "gameid")) {
        CHECK(param(post, "m", hash_seen, sizeof hash_seen) != NULL);
        respond(id, 200, !strcmp(hash_seen, ELF_HASH) ? "{\"Success\":true,\"GameID\":3030}" : "{\"Success\":true,\"GameID\":0}");
    } else if (!strcmp(r, "startsession")) {
        started++;
        if (param(post, "h", v, sizeof v) == NULL || strcmp(v, "0") != 0) {
            start_h0 = 0;
        }
        respond(id, 200, "{\"Success\":true,\"Unlocks\":[],\"HardcoreUnlocks\":[],\"ServerNow\":1700000000}");
    } else if (!strcmp(r, "awardachievement")) {
        awards++;
        if (award_ok < 16 && param(post, "a", v, sizeof v) != NULL) {
            snprintf(award_ids[award_ok], sizeof award_ids[0], "%s", v);
        }
        award_ok++;
        if (award_refuse) {
            respond(id, 200, "{\"Success\":false,\"Error\":\"Achievement not found\",\"Code\":\"not_found\",\"Status\":404}");
            return 0;
        }
        if (param(post, "h", v, sizeof v) == NULL || strcmp(v, "0") != 0) {
            award_h0 = 0;
        }
        {
            char answer[200];

            snprintf(answer, sizeof answer, "{\"Success\":true,\"Score\":20,\"SoftcoreScore\":20,\"AchievementID\":%s,\"AchievementsRemaining\":%d}",
                     param(post, "a", v, sizeof v) != NULL ? v : "0", tiny_set ? 0 : 3);
            respond(id, 200, answer);
        }
    } else if (!strcmp(r, "ping")) {
        respond(id, 200, "{\"Success\":true}");
    } else {
        respond(id, 404, "{\"Success\":false,\"Error\":\"?\"}");
    }
    return 0;
}

static void fake_poll(void *user, P4RaCore *core)
{
    int i, n = done_count;
    static Done copy[MAX_DONE]; /* static: the stack-use study runs the test on a small stack */

    (void)user;
    memcpy(copy, done_queue, sizeof(Done) * (size_t)n);
    done_count = 0;
    for (i = 0; i < n; i++) {
        p4ra_core_complete(core, copy[i].id, copy[i].status, copy[i].body, strlen(copy[i].body));
    }
}

/* ---- sinks --------------------------------------------------------------------------------------------------------------------------------------- */
#define NOTICE_MAX 64
typedef struct Seen {
    P4RaNoticeKind kind;
    unsigned id, points;
    char title[96], text[160];
} Seen;
static Seen seen[NOTICE_MAX];
static int seen_notices;
static int unlock_notices, game_notices, error_notices, login_notices;
static char last_unlock_title[96];
static unsigned last_points;
static void notice_sink(void *user, const P4RaNotice *n)
{
    (void)user;
    CHECK(n->title != NULL && n->text != NULL && n->image_url != NULL);
    if (seen_notices < NOTICE_MAX) {
        Seen *s = &seen[seen_notices++];

        s->kind = n->kind;
        s->id = n->id;
        s->points = n->points;
        snprintf(s->title, sizeof s->title, "%s", n->title);
        snprintf(s->text, sizeof s->text, "%s", n->text);
    }
    if (n->kind == P4RA_NOTICE_UNLOCK) {
        unlock_notices++;
        snprintf(last_unlock_title, sizeof last_unlock_title, "%s", n->title);
        last_points = n->points;
    } else if (n->kind == P4RA_NOTICE_GAME_READY) {
        game_notices++;
    } else if (n->kind == P4RA_NOTICE_SIGN_IN_FAILED || n->kind == P4RA_NOTICE_SIGN_IN_AGAIN || n->kind == P4RA_NOTICE_SERVER_ERROR) {
        error_notices++;
    } else if (n->kind == P4RA_NOTICE_SIGNED_IN) {
        login_notices++;
    }
}
static int count_kind(P4RaNoticeKind kind)
{
    int i, n = 0;

    for (i = 0; i < seen_notices; i++) {
        n += seen[i].kind == kind;
    }
    return n;
}
static const Seen *last_kind(P4RaNoticeKind kind)
{
    int i;

    for (i = seen_notices - 1; i >= 0; i--) {
        if (seen[i].kind == kind) {
            return &seen[i];
        }
    }
    return NULL;
}
static int unmapped_logs;
static void log_sink(void *user, const char *message)
{
    (void)user;
    if (strstr(message, kPassword) != NULL || strstr(message, kToken) != NULL || strstr(message, "Pa%24%24") != NULL) {
        logs_leak = 1;
    }
    if (strstr(message, "unmapped read") != NULL) {
        unmapped_logs++;
    }
}

static uint64_t clock_sink(void *user)
{
    (void)user;
    return fake_ms;
}

static P4RaCore *make_core(void)
{
    P4RaConfig config;

    memset(&config, 0, sizeof config);
    config.user_agent_base = "Izanagi/test (host)";
    config.transport.submit = fake_submit;
    config.transport.poll = fake_poll;
    config.on_notice = notice_sink;
    config.on_log = log_sink;
    config.now_ms = clock_sink;
    return p4ra_core_create(&config);
}

static void pump(P4RaCore *core, int rounds)
{
    int i;

    for (i = 0; i < rounds; i++) {
        p4ra_core_tick(core, 0);
    }
}

static uint8_t *ram(uint32_t address)
{
    return (uint8_t *)P4_G2H(address);
}

static unsigned login_result_ok, login_result_called;
static char login_result_token[64];
static void login_cb(void *user, int ok, const char *name, const char *token, const char *message)
{
    (void)user;
    (void)name;
    (void)message;
    login_result_called++;
    login_result_ok = (unsigned)ok;
    snprintf(login_result_token, sizeof login_result_token, "%s", token);
}

static void test_gate(void)
{
    P4RaGateInput ok = {1, 1, 1, 0, 0, 0, 1, 1, 1, 1, 0};
    P4RaGateInput g;

    CHECK(p4ra_gate_reason(&ok) == NULL);
    g = ok; g.enabled = 0; CHECK(p4ra_gate_reason(&g) != NULL && p4ra_gate_reason(&g)[0] == '\0');
    g = ok; g.player_run = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "harness") != NULL);
    g = ok; g.plain_ps2 = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "Golden") != NULL);
    g = ok; g.hard_mode = 1; g.mods_staged = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "Hard mode") != NULL);
    g = ok; g.mods_staged = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "mods") != NULL);
    g = ok; g.packs_staged = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "packs") != NULL);
    g = ok; g.scripted = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "scripted") != NULL);
    g = ok; g.supported_os = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "platform") != NULL);
    g = ok; g.has_user = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "--ra-login") != NULL);
    g = ok; g.has_token = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "--ra-login") != NULL);
    g = ok; g.has_disc = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "disc") != NULL);
}

static void test_cosmetic(void)
{
    /* the mod policy: cosmetic only = a cosmetic claim and none of the gameplay claims (packages.h, p4_package_provider_claims) */
    CHECK(p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_COSMETIC));
    CHECK(!p4ra_gate_claims_cosmetic_only(0)); /* no claim at all is not proof of anything */
    CHECK(!p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_COSMETIC | P4_PACKAGE_CLAIM_FILES));
    CHECK(!p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_COSMETIC | P4_PACKAGE_CLAIM_SCRIPT));
    CHECK(!p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_COSMETIC | P4_PACKAGE_CLAIM_SEMANTIC));
    CHECK(!p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_COSMETIC | P4_PACKAGE_CLAIM_TABLES));
    CHECK(!p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_COSMETIC | P4_PACKAGE_CLAIM_NATIVE));
    CHECK(!p4ra_gate_claims_cosmetic_only(P4_PACKAGE_CLAIM_FILES | P4_PACKAGE_CLAIM_SCRIPT | P4_PACKAGE_CLAIM_SEMANTIC | P4_PACKAGE_CLAIM_TABLES));
}

static void push(P4RaNoticeKind kind, unsigned id, const char *title, const char *text, unsigned points)
{
    P4RaNotice n;

    n.kind = kind;
    n.id = id;
    n.title = title;
    n.text = text;
    n.image_url = "";
    n.points = points;
    p4ra_ui_push(&n);
}

static void test_toast(void)
{
    char folded[64];
    int i, base;

    CHECK(p4ra_ui_fold(folded, sizeof folded, "Plain title", 40) == 11 && !strcmp(folded, "Plain title"));
    p4ra_ui_fold(folded, sizeof folded, "Caf\xC3\xA9 \xE2\x80\x9CX\xE2\x80\x9D", 40); /* UTF-8 folds to one '?' per character's lead byte... */
    CHECK(strchr(folded, '\xC3') == NULL && strchr(folded, '?') != NULL);
    p4ra_ui_fold(folded, sizeof folded, "0123456789012345678901234567890123456789012345", 20);
    CHECK(strlen(folded) == 20 && !strcmp(folded + 17, "..."));
    push(P4RA_NOTICE_UNLOCK, 1, "Defeat Shadow Yosuke \xE2\x80\x93 [NG]", "desc", 5);
    push(P4RA_NOTICE_UNLOCK, 2, "Second", "desc", 10);
    p4ra_ui_update(1);
    CHECK(overlay_live == 2 && overlay_added == 2);
    CHECK(!strcmp(overlay_text[0], "RETROACHIEVEMENT UNLOCKED (5)")); /* labelled as RetroAchievements */
    CHECK(services_prepared >= 1 && status_calls == 1 && status_rows == 2); /* the first toast switches the draw seam on */
    CHECK(strncmp(overlay_text[1], "Defeat Shadow Yosuke ", 21) == 0);
    for (i = 0; i < 149; i++) {
        p4ra_ui_update(1);
    }
    CHECK(overlay_live == 2 && overlay_removed == 0); /* 149 ticks after it appeared: still up */
    p4ra_ui_update(1);
    CHECK(overlay_live == 0 && overlay_removed == 2); /* the 150th (5 s): gone */
    CHECK(status_calls == 2 && status_rows == 0); /* and the last one gone switches it off */
    p4ra_ui_update(1);
    CHECK(overlay_live == 2 && !strcmp(overlay_text[2], "RETROACHIEVEMENT UNLOCKED (10)")); /* the second one starts next */
    p4ra_ui_release();
    CHECK(overlay_live == 0);

    /* a set completed: bigger, eight seconds; the no-set note: quiet, three seconds; every toast says RetroAchievements */
    base = overlay_added;
    push(P4RA_NOTICE_COMPLETED, 0, "Shin Megami Tensei: Persona 4", "", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 2 && strstr(overlay_text[base], "RETROACHIEVEMENTS") != NULL && strstr(overlay_text[base], "COMPLETED") != NULL);
    CHECK(overlay_scale[base] > 1.0f && overlay_scale[base + 1] > 1.0f);
    for (i = 0; i < 239; i++) {
        p4ra_ui_update(1);
    }
    CHECK(overlay_live == 2);
    p4ra_ui_update(1);
    CHECK(overlay_live == 0);
    base = overlay_added;
    push(P4RA_NOTICE_GAME_NOT_FOUND, 0, "", "No achievement set for this copy", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 2 && !strcmp(overlay_text[base], "RETROACHIEVEMENTS") && !strcmp(overlay_text[base + 1], "No achievement set for this copy"));
    for (i = 0; i < 89; i++) {
        p4ra_ui_update(1);
    }
    CHECK(overlay_live == 2);
    p4ra_ui_update(1);
    CHECK(overlay_live == 0);

    /* the other toast kinds each carry the label */
    {
        static const P4RaNoticeKind kinds[] = {P4RA_NOTICE_SIGNED_IN, P4RA_NOTICE_SIGN_IN_FAILED, P4RA_NOTICE_SIGN_IN_AGAIN, P4RA_NOTICE_GAME_READY,
                                               P4RA_NOTICE_SERVER_ERROR, P4RA_NOTICE_DISCONNECTED, P4RA_NOTICE_RECONNECTED};
        unsigned k;

        for (k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
            base = overlay_added;
            push(kinds[k], 0, "Tester", "text", 0);
            p4ra_ui_update(1);
            CHECK(overlay_live == 2 && strncmp(overlay_text[base], "RETROACHIEVEMENTS", 17) == 0);
            p4ra_ui_release();
        }
    }

    /* the progress indicator: one corner line until its hide event; a new value replaces it; five seconds at most */
    base = overlay_added;
    push(P4RA_NOTICE_PROGRESS, 7005, "Counting", "3/10", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 1 && !strcmp(overlay_text[base], "Counting 3/10") && overlay_align[base] == P4_UI_ALIGN_RIGHT && p4ra_ui_progress_shown());
    push(P4RA_NOTICE_PROGRESS, 7005, "Counting", "6/10", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 1 && !strcmp(overlay_text[overlay_added - 1], "Counting 6/10"));
    push(P4RA_NOTICE_PROGRESS_HIDE, 0, "", "", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 0 && !p4ra_ui_progress_shown());
    push(P4RA_NOTICE_PROGRESS, 7005, "Counting", "9/10", 0);
    p4ra_ui_update(1);
    for (i = 0; i < 148; i++) {
        p4ra_ui_update(1);
    }
    CHECK(overlay_live == 1);
    p4ra_ui_update(2);
    CHECK(overlay_live == 0);

    /* the challenge indicator: a small line while any challenge is under way */
    base = overlay_added;
    push(P4RA_NOTICE_CHALLENGE_SHOW, 7006, "Primed", "", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 1 && !strcmp(overlay_text[base], "CHALLENGE: Primed") && overlay_align[base] == P4_UI_ALIGN_LEFT && p4ra_ui_challenges() == 1);
    push(P4RA_NOTICE_CHALLENGE_SHOW, 7007, "Other", "", 0);
    p4ra_ui_update(0);
    CHECK(overlay_live == 1 && !strcmp(overlay_text[overlay_added - 1], "CHALLENGES: 2") && p4ra_ui_challenges() == 2);
    push(P4RA_NOTICE_CHALLENGE_HIDE, 7006, "Primed", "", 0);
    p4ra_ui_update(0);
    CHECK(overlay_live == 1 && !strcmp(overlay_text[overlay_added - 1], "CHALLENGE: Other"));
    push(P4RA_NOTICE_CHALLENGE_HIDE, 7007, "Other", "", 0);
    p4ra_ui_update(0);
    CHECK(overlay_live == 0 && p4ra_ui_challenges() == 0);

    /* a toast, the progress line and the challenge line together are the four runs the overlay allows */
    push(P4RA_NOTICE_UNLOCK, 1, "A", "d", 1);
    push(P4RA_NOTICE_PROGRESS, 1, "B", "1/2", 0);
    push(P4RA_NOTICE_CHALLENGE_SHOW, 2, "C", "", 0);
    p4ra_ui_update(1);
    CHECK(overlay_live == 4);
    p4ra_ui_release();
    CHECK(overlay_live == 0 && p4ra_ui_challenges() == 0 && p4ra_ui_queued() == 0);
}

static unsigned list_count, list_unlocked;
static char list_groups[16][16];
static void list_cb(const P4RaAchievement *a, void *user)
{
    (void)user;
    CHECK(a->title != NULL && a->description != NULL && a->group != NULL && a->progress != NULL);
    if (list_count < 16) {
        snprintf(list_groups[list_count], sizeof list_groups[0], "%s", a->group);
    }
    list_count++;
    list_unlocked += (unsigned)a->unlocked;
}

static unsigned list_of(P4RaCore *core)
{
    list_count = list_unlocked = 0;
    CHECK(p4ra_core_list(core, list_cb, NULL) == (int)list_count);
    return list_count;
}

static int unlocks_of(const char *title)
{
    int i, n = 0;

    for (i = 0; i < seen_notices; i++) {
        n += seen[i].kind == P4RA_NOTICE_UNLOCK && !strcmp(seen[i].title, title);
    }
    return n;
}

static void test_events(void)
{
    P4RaCore *core = make_core();
    const P4RaStats *s = p4ra_core_stats(core);
    int i, before;

    seen_notices = 0;
    memset(ram(0x00200000u), 0, 0x100);
    memset(ram(0x00300000u), 0, 0x100);
    CHECK(p4ra_core_status(core) == P4RA_STATUS_SIGNED_OUT);
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0);
    CHECK(p4ra_core_status(core) == P4RA_STATUS_SIGNING_IN);
    CHECK(p4ra_core_load_iso(core, ISO_NAME) == 0);
    CHECK(p4ra_core_status(core) == P4RA_STATUS_LOADING);
    pump(core, 40);
    CHECK(p4ra_core_status(core) == P4RA_STATUS_ACTIVE);
    CHECK(seen_notices == 2 && seen[0].kind == P4RA_NOTICE_SIGNED_IN && !strcmp(seen[0].title, "Tester"));
    CHECK(seen[1].kind == P4RA_NOTICE_GAME_READY && !strcmp(seen[1].text, "0 of 6 achievements unlocked (casual)") && !strcmp(seen[1].title, "Shin Megami Tensei: Persona 4"));

    /* the list: everything is locked, in the group order Almost There, Locked, Unlocked */
    CHECK(list_of(core) == 6 && list_unlocked == 0 && !strcmp(list_groups[0], "Locked"));
    p4ra_core_tick(core, 1);
    p4ra_core_tick(core, 1); /* every achievement is active and has seen memory once */

    /* a measured achievement: progress shows, then hides when rcheevos' timer says so (a minute of fake time is enough, the timer is a few seconds) */
    *ram(0x00200020u) = 3;
    p4ra_core_tick(core, 1);
    pump(core, 2);
    CHECK(count_kind(P4RA_NOTICE_PROGRESS) >= 1 && !strcmp(last_kind(P4RA_NOTICE_PROGRESS)->text, "3/10") && !strcmp(last_kind(P4RA_NOTICE_PROGRESS)->title, "Counting"));
    CHECK(count_kind(P4RA_NOTICE_PROGRESS_HIDE) == 0);
    fake_ms += 60000;
    pump(core, 3);
    CHECK(count_kind(P4RA_NOTICE_PROGRESS_HIDE) == 1);

    /* a challenge: primed shows, unprimed hides */
    *ram(0x00200030u) = 1;
    p4ra_core_tick(core, 1);
    pump(core, 2);
    CHECK(count_kind(P4RA_NOTICE_CHALLENGE_SHOW) == 1 && last_kind(P4RA_NOTICE_CHALLENGE_SHOW)->id == 7006 && !strcmp(last_kind(P4RA_NOTICE_CHALLENGE_SHOW)->title, "Primed"));
    *ram(0x00200030u) = 0;
    p4ra_core_tick(core, 1);
    pump(core, 2);
    CHECK(count_kind(P4RA_NOTICE_CHALLENGE_HIDE) == 1 && last_kind(P4RA_NOTICE_CHALLENGE_HIDE)->id == 7006);
    CHECK(unlocks_of("Primed") == 0);

    /* an unlock earned while the server cannot be reached: the popup is immediate, the award is kept, retried on the idle path and sent exactly once when the server is back */
    awards = award_ok = award_attempts = 0;
    server_down = 1;
    before = count_kind(P4RA_NOTICE_UNLOCK);
    *ram(0x00200000u) = 5;
    p4ra_core_tick(core, 1);
    CHECK(count_kind(P4RA_NOTICE_UNLOCK) == before + 1 && unlocks_of("Byte one") == 1 && last_points == 5);
    pump(core, 6);
    CHECK(count_kind(P4RA_NOTICE_DISCONNECTED) == 1 && s->offline_pending == 1 && award_ok == 0 && award_attempts >= 2);
    CHECK(count_kind(P4RA_NOTICE_RECONNECTED) == 0);
    fake_ms += 3000;
    pump(core, 4);
    CHECK(award_ok == 0 && count_kind(P4RA_NOTICE_RECONNECTED) == 0 && p4ra_core_pending(core) == 0);
    server_down = 0;
    fake_ms += 10000;
    for (i = 0; i < 10 && award_ok == 0; i++) {
        p4ra_core_idle(core); /* the paused path: no evaluation, just the queue */
    }
    pump(core, 4);
    CHECK(award_ok == 1 && !strcmp(award_ids[0], "7001") && award_h0);
    CHECK(count_kind(P4RA_NOTICE_RECONNECTED) == 1 && s->offline_pending == 0);
    p4ra_core_tick(core, 1);
    p4ra_core_idle(core);
    pump(core, 3);
    CHECK(award_ok == 1 && unlocks_of("Byte one") == 1); /* once: not again after the reconnect */

    /* a server that refuses an award for good: an error notice, no retry storm */
    award_refuse = 1;
    ram(0x00300004u)[0] = 0x34;
    ram(0x00300004u)[1] = 0x12;
    p4ra_core_tick(core, 1);
    pump(core, 4);
    award_refuse = 0;
    CHECK(unlocks_of("Word two") == 1 && count_kind(P4RA_NOTICE_SERVER_ERROR) == 1 && strstr(last_kind(P4RA_NOTICE_SERVER_ERROR)->text, "Achievement") != NULL);

    /* rc_client_reset forgets half-done hit counts: 59 ticks, a reset, then the full 60 are needed again */
    *ram(0x00200010u) = 3;
    for (i = 0; i < 59; i++) {
        p4ra_core_tick(core, 1);
    }
    p4ra_core_reset(core);
    CHECK(s->resets == 1);
    *ram(0x00200010u) = 0;
    p4ra_core_tick(core, 1);
    *ram(0x00200010u) = 3;
    for (i = 0; i < 59; i++) {
        p4ra_core_tick(core, 1);
    }
    pump(core, 3);
    CHECK(unlocks_of("Hits three") == 0);
    p4ra_core_tick(core, 1);
    pump(core, 3);
    CHECK(unlocks_of("Hits three") == 1);

    /* the list: locked first, then the unlocked ones, and last the one rcheevos switched off because its memory (the kernel area) is not in this port's view */
    CHECK(list_of(core) == 6 && list_unlocked == 3 && !strcmp(list_groups[0], "Locked") && !strcmp(list_groups[1], "Locked") && !strcmp(list_groups[2], "Unlocked") &&
          !strcmp(list_groups[4], "Unlocked") && !strcmp(list_groups[5], "Unsupported"));
    CHECK(s->achievements_unlocked >= 3);

    /* signing out unloads the set and forgets the user */
    p4ra_core_logout(core);
    CHECK(p4ra_core_status(core) == P4RA_STATUS_SIGNED_OUT && s->user[0] == '\0' && list_of(core) == 0);
    p4ra_core_destroy(core);
}

static void test_completed_and_sign_in(void)
{
    P4RaCore *core;
    const P4RaStats *s;
    int before, again;

    /* a one-achievement set: earning it completes the game */
    tiny_set = 1;
    core = make_core();
    s = p4ra_core_stats(core);
    memset(ram(0x00200000u), 0, 0x100);
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0 && p4ra_core_load_iso(core, ISO_NAME) == 0);
    pump(core, 40);
    CHECK(s->game_loaded && s->achievements == 1);
    p4ra_core_tick(core, 1);
    p4ra_core_tick(core, 1);
    *ram(0x00200000u) = 5;
    p4ra_core_tick(core, 1);
    pump(core, 4);
    p4ra_core_tick(core, 1);
    pump(core, 2);
    CHECK(count_kind(P4RA_NOTICE_COMPLETED) == 1 && !strcmp(last_kind(P4RA_NOTICE_COMPLETED)->title, "Shin Megami Tensei: Persona 4"));
    p4ra_core_destroy(core);
    tiny_set = 0;

    /* a stored token RetroAchievements refuses asks for a new sign-in; a wrong password and a missing connection are plain failures */
    core = make_core();
    s = p4ra_core_stats(core);
    bad_token = 1;
    again = before = count_kind(P4RA_NOTICE_SIGN_IN_AGAIN);
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0);
    pump(core, 10);
    bad_token = 0;
    CHECK(count_kind(P4RA_NOTICE_SIGN_IN_AGAIN) == before + 1 && !s->logged_in && p4ra_core_status(core) == P4RA_STATUS_SIGNED_OUT);
    CHECK(strstr(last_kind(P4RA_NOTICE_SIGN_IN_AGAIN)->text, "Sign in again") != NULL);
    before = count_kind(P4RA_NOTICE_SIGN_IN_FAILED);
    server_down = 1;
    CHECK(p4ra_core_login_password(core, "Tester", kPassword, login_cb, NULL) == 0);
    pump(core, 10);
    server_down = 0;
    CHECK(count_kind(P4RA_NOTICE_SIGN_IN_FAILED) == before + 1 && !s->logged_in && p4ra_core_status(core) == P4RA_STATUS_SIGNED_OUT);
    CHECK(count_kind(P4RA_NOTICE_SIGN_IN_AGAIN) == again + 1);
    p4ra_core_destroy(core);
}

/* Android gives the game the disc as an open descriptor ("fd:N", p4_os_fopen_rb): the same hash and the same set come out of it (POSIX only: Windows has no fd: syntax). */
static void test_fd_disc(void)
{
#ifndef _WIN32
    P4RaCore *core = make_core();
    const P4RaStats *s = p4ra_core_stats(core);
    char path[32];
    int fd = open(ISO_NAME, O_RDONLY);

    CHECK(fd >= 0);
    snprintf(path, sizeof path, "fd:%d", fd);
    hash_seen[0] = '\0';
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0 && p4ra_core_load_iso(core, path) == 0);
    pump(core, 40);
    CHECK(!strcmp(hash_seen, ELF_HASH) && s->game_loaded && s->game_id == GAME_ID);
    p4ra_core_destroy(core);
    close(fd);
#endif
}

int main(void)
{
    P4RaCore *core;
    const P4RaStats *s;
    uint8_t scratch[8];
    uint64_t frames;
    int i, err0;

    if (p4t_guest_map(0x00200000u, 0x200000u) != 0) {
        fprintf(stderr, "ra_test: no guest memory\n");
        return 77;
    }
    test_gate();
    test_cosmetic();
    test_toast();
    write_disc();

    core = make_core();
    CHECK(core != NULL);
    s = p4ra_core_stats(core);
    CHECK(s->hardcore == 0 && rc_client_get_hardcore_enabled((rc_client_t *)p4ra_core_client(core)) == 0);
    {
        char agent[200];

        p4ra_core_user_agent(core, agent, sizeof agent);
        CHECK(strncmp(agent, "Izanagi/test (host) rcheevos/", 29) == 0);
    }

    /* login with the token, load the disc: the hash is the independent one */
    memset(ram(0x00200000u), 0, 0x100);
    memset(ram(0x00300000u), 0, 0x100);
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0);
    CHECK(p4ra_core_load_iso(core, ISO_NAME) == 0);
    pump(core, 40);
    CHECK(s->logged_in && !strcmp(s->user, "Tester") && login_notices == 1);
    CHECK(!strcmp(hash_seen, ELF_HASH));
    CHECK(s->game_loaded && s->game_id == GAME_ID && game_notices == 1);
    CHECK(s->achievements == 6);
    CHECK(started == 1 && start_h0);
    CHECK(s->hardcore == 0 && rc_client_get_hardcore_enabled((rc_client_t *)p4ra_core_client(core)) == 0);
    CHECK(agent_ok);

    /* the kernel-area read of the fourth achievement was refused and logged once */
    CHECK(s->unmapped_reads >= 1 && s->first_unmapped == 0x10u && unmapped_logs == 1);

    /* sub-tick updates evaluate nothing; ticks evaluate twice */
    frames = s->frames;
    for (i = 0; i < 5; i++) {
        p4ra_core_tick(core, 0);
    }
    CHECK(s->frames == frames);
    p4ra_core_tick(core, 1); /* memory is still zero: every achievement goes active (false once) */
    p4ra_core_tick(core, 1);
    CHECK(s->frames == frames + 4);
    CHECK(unlock_notices == 0);

    /* a byte at a System RAM address */
    *ram(0x00200000u) = 5;
    p4ra_core_tick(core, 1);
    CHECK(p4ra_core_pending(core) == 1); /* the award is in flight until the transport answers */
    pump(core, 3);
    CHECK(p4ra_core_pending(core) == 0);
    CHECK(unlock_notices == 1 && !strcmp(last_unlock_title, "Byte one") && last_points == 5);
    CHECK(awards == 1 && award_h0);
    p4ra_core_tick(core, 1);
    pump(core, 3);
    CHECK(unlock_notices == 1 && awards == 1);

    /* a 16-bit word */
    ram(0x00300004u)[0] = 0x34;
    ram(0x00300004u)[1] = 0x12;
    p4ra_core_tick(core, 1);
    pump(core, 3);
    CHECK(unlock_notices == 2 && !strcmp(last_unlock_title, "Word two") && awards == 2 && award_h0);

    /* a hit count of 120 evaluations is 60 ticks, not 120 */
    *ram(0x00200010u) = 3;
    for (i = 0; i < 59; i++) {
        p4ra_core_tick(core, 1);
    }
    pump(core, 3);
    CHECK(unlock_notices == 2);
    p4ra_core_tick(core, 1);
    pump(core, 3);
    CHECK(unlock_notices == 3 && !strcmp(last_unlock_title, "Hits three") && awards == 3);

    /* the kernel-area achievement never fires, and what the view cannot represent is refused */
    CHECK(unlock_notices == 3);
    CHECK(p4ra_core_peek(core, 0x00000010u, scratch, 1) == 0);
    CHECK(p4ra_core_peek(core, P4RA_SCRATCHPAD_FIRST, scratch, 4) == 0);
    CHECK(p4ra_core_peek(core, 0x01FFFFFEu, scratch, 4) == 0);
    CHECK(p4ra_core_peek(core, 0x02000000u + 0x4000u, scratch, 1) == 0);
    CHECK(p4ra_core_peek(core, 0x00200000u, scratch, 4) == 4 && scratch[0] == 5);
    CHECK(p4ra_core_peek(core, 0x00200000u, scratch, 0) == 0);
    CHECK(s->hardcore == 0 && s->unlocks == 3);

    /* something switches hardcore on behind our back: a fresh login puts Casual mode back */
    rc_client_set_hardcore_enabled((rc_client_t *)p4ra_core_client(core), 1);
    p4ra_core_logout(core);
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0);
    pump(core, 10);
    CHECK(s->logged_in && s->hardcore == 0 && rc_client_get_hardcore_enabled((rc_client_t *)p4ra_core_client(core)) == 0);
    p4ra_core_destroy(core);

    /* an unknown disc: no set, a clear notice, nothing evaluated */
    {
        FILE *f = fopen(ISO_NAME, "r+b");
        unsigned char b;

        CHECK(f != NULL);
        fseek(f, 20 * 2048 + 100, SEEK_SET);
        CHECK(fread(&b, 1, 1, f) == 1);
        b = (unsigned char)(b ^ 0xFF);
        fseek(f, 20 * 2048 + 100, SEEK_SET);
        fwrite(&b, 1, 1, f);
        fclose(f);
    }
    core = make_core();
    s = p4ra_core_stats(core);
    err0 = error_notices;
    CHECK(p4ra_core_login_token(core, "Tester", kToken) == 0);
    CHECK(p4ra_core_load_iso(core, ISO_NAME) == 0);
    pump(core, 40);
    CHECK(!s->game_loaded && s->game_id == 0);
    CHECK(strcmp(hash_seen, ELF_HASH) != 0);
    p4ra_core_tick(core, 1);
    CHECK(s->frames == 0);
    CHECK(count_kind(P4RA_NOTICE_GAME_NOT_FOUND) == 1 && p4ra_core_status(core) == P4RA_STATUS_NO_GAME);
    CHECK(p4ra_core_load_iso(core, ISO_NAME) == 0); /* asked again: still told only once */
    pump(core, 20);
    CHECK(count_kind(P4RA_NOTICE_GAME_NOT_FOUND) == 1 && list_of(core) == 0);
    p4ra_core_destroy(core);

    /* the password login: wrong first, then right; neither the password nor the token reaches a log line */
    core = make_core();
    s = p4ra_core_stats(core);
    fail_next_login = 1;
    CHECK(p4ra_core_login_password(core, "Tester", kPassword, login_cb, NULL) == 0);
    pump(core, 10);
    CHECK(login_result_called == 1 && login_result_ok == 0 && !s->logged_in && error_notices > err0);
    fail_next_login = 0;
    CHECK(p4ra_core_login_password(core, "Tester", kPassword, login_cb, NULL) == 0);
    pump(core, 10);
    CHECK(login_result_called == 2 && login_result_ok == 1 && !strcmp(login_result_token, kToken) && s->logged_in && s->hardcore == 0);
    CHECK(!logs_leak);
    CHECK(secret1[0] == 'P');
    p4ra_core_destroy(core);

    write_disc();
    test_events();
    test_completed_and_sign_in();
    test_fd_disc();

    remove(ISO_NAME);
    printf("ra_test: ok (%d requests seen, last agent %s)\n", seen_count, agent_seen);
    return 0;
}
