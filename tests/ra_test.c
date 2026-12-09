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
 *   - the gate refuses every row of its matrix; the toast text is folded to the game's glyphs and shown for 5 s through the overlay. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guest_test.h"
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
static int overlay_live, overlay_added, overlay_removed;
static char overlay_text[4][P4_UI_OVERLAY_TEXT_MAX];
int p4_ui_overlay_add(uint32_t owner, const P4UiOverlayItem *item)
{
    CHECK(owner == P4RA_UI_OWNER);
    CHECK(item->kind == P4_UI_ITEM_TEXT && item->context == P4_UI_CONTEXT_SCREEN);
    strcpy(overlay_text[overlay_added % 4], item->text);
    overlay_live++;
    return overlay_added++;
}
int p4_ui_overlay_remove(uint32_t owner, int handle)
{
    (void)owner;
    (void)handle;
    overlay_live--;
    overlay_removed++;
    return 0;
}
void p4_ui_overlay_release_owner(uint32_t owner)
{
    (void)owner;
    overlay_live = 0;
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
    "{\"ID\":7004,\"Title\":\"Kernel peek\",\"Description\":\"reads the kernel area\",\"Flags\":3,\"Points\":1,\"MemAddr\":\"0xH00000010=1\",\"Author\":\"x\",\"BadgeName\":\"00004\",\"Created\":1,\"Modified\":1}"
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
    if (!strcmp(r, "login2")) {
        char p[80];

        if (param(post, "p", p, sizeof p) != NULL) { /* password login: "Pa%24%24w0rd%21x" */
            if (fail_next_login || strstr(p, "Pa%24%24w0rd%21x") == NULL) {
                respond(id, 200, "{\"Success\":false,\"Error\":\"Invalid User/Password combination. Please try again\",\"Code\":\"invalid_credentials\",\"Status\":401}");
            } else {
                respond(id, 200, "{\"Success\":true,\"User\":\"Tester\",\"DisplayName\":\"Tester\",\"Token\":\"TOKEN4TEST123\",\"Score\":10,\"SoftcoreScore\":5,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}");
            }
        } else {
            CHECK(param(post, "t", v, sizeof v) != NULL && !strcmp(v, kToken));
            respond(id, 200, "{\"Success\":true,\"User\":\"Tester\",\"DisplayName\":\"Tester\",\"Token\":\"TOKEN4TEST123\",\"Score\":10,\"SoftcoreScore\":5,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}");
        }
    } else if (!strcmp(r, "achievementsets") || !strcmp(r, "patch")) {
        CHECK(param(post, "m", hash_seen, sizeof hash_seen) != NULL);
        respond(id, 200, !strcmp(hash_seen, ELF_HASH) ? kPatch : "{\"Success\":false,\"Error\":\"Unknown game\",\"Code\":\"not_found\",\"Status\":404}");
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
        if (param(post, "h", v, sizeof v) == NULL || strcmp(v, "0") != 0) {
            award_h0 = 0;
        }
        respond(id, 200, "{\"Success\":true,\"Score\":20,\"SoftcoreScore\":20,\"AchievementID\":0,\"AchievementsRemaining\":3}");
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
static int unlock_notices, game_notices, error_notices, login_notices;
static char last_unlock_title[96];
static unsigned last_points;
static void notice_sink(void *user, P4RaNoticeKind kind, const char *title, const char *text, unsigned points)
{
    (void)user;
    (void)text;
    if (kind == P4RA_NOTICE_UNLOCK) {
        unlock_notices++;
        snprintf(last_unlock_title, sizeof last_unlock_title, "%s", title);
        last_points = points;
    } else if (kind == P4RA_NOTICE_GAME) {
        game_notices++;
    } else if (kind == P4RA_NOTICE_ERROR) {
        error_notices++;
    } else if (kind == P4RA_NOTICE_LOGIN) {
        login_notices++;
    }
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

static P4RaCore *make_core(void)
{
    P4RaConfig config;

    memset(&config, 0, sizeof config);
    config.user_agent_base = "Izanagi/test (host)";
    config.transport.submit = fake_submit;
    config.transport.poll = fake_poll;
    config.on_notice = notice_sink;
    config.on_log = log_sink;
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
    P4RaGateInput ok = {1, 1, 1, 0, 0, 0, 1, 1, 1, 1};
    P4RaGateInput g;

    CHECK(p4ra_gate_reason(&ok) == NULL);
    g = ok; g.enabled = 0; CHECK(p4ra_gate_reason(&g) != NULL && p4ra_gate_reason(&g)[0] == '\0');
    g = ok; g.player_run = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "harness") != NULL);
    g = ok; g.plain_ps2 = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "Golden") != NULL);
    g = ok; g.mods_staged = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "mods") != NULL);
    g = ok; g.packs_staged = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "packs") != NULL);
    g = ok; g.scripted = 1; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "scripted") != NULL);
    g = ok; g.supported_os = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "platform") != NULL);
    g = ok; g.has_user = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "--ra-login") != NULL);
    g = ok; g.has_token = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "--ra-login") != NULL);
    g = ok; g.has_disc = 0; CHECK(p4ra_gate_reason(&g) != NULL && strstr(p4ra_gate_reason(&g), "disc") != NULL);
}

static void test_toast(void)
{
    char folded[64];
    int i;

    CHECK(p4ra_ui_fold(folded, sizeof folded, "Plain title", 40) == 11 && !strcmp(folded, "Plain title"));
    p4ra_ui_fold(folded, sizeof folded, "Caf\xC3\xA9 \xE2\x80\x9CX\xE2\x80\x9D", 40); /* UTF-8 folds to one '?' per character's lead byte... */
    CHECK(strchr(folded, '\xC3') == NULL && strchr(folded, '?') != NULL);
    p4ra_ui_fold(folded, sizeof folded, "0123456789012345678901234567890123456789012345", 20);
    CHECK(strlen(folded) == 20 && !strcmp(folded + 17, "..."));
    p4ra_ui_push(P4RA_NOTICE_UNLOCK, "Defeat Shadow Yosuke \xE2\x80\x93 [NG]", "desc", 5);
    p4ra_ui_push(P4RA_NOTICE_UNLOCK, "Second", "desc", 10);
    p4ra_ui_update(1);
    CHECK(overlay_live == 2 && overlay_added == 2);
    CHECK(!strcmp(overlay_text[0], "ACHIEVEMENT UNLOCKED (5)"));
    CHECK(strncmp(overlay_text[1], "Defeat Shadow Yosuke ", 21) == 0);
    for (i = 0; i < 149; i++) {
        p4ra_ui_update(1);
    }
    CHECK(overlay_live == 2 && overlay_removed == 0); /* 149 ticks after it appeared: still up */
    p4ra_ui_update(1);
    CHECK(overlay_live == 0 && overlay_removed == 2); /* the 150th (5 s): gone */
    p4ra_ui_update(1);
    CHECK(overlay_live == 2 && !strcmp(overlay_text[0 + 2], "ACHIEVEMENT UNLOCKED (10)")); /* the second one starts next */
    p4ra_ui_release();
    CHECK(overlay_live == 0);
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
    CHECK(s->achievements == 4);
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

    remove(ISO_NAME);
    printf("ra_test: ok (%d requests seen, last agent %s)\n", seen_count, agent_seen);
    return 0;
}
