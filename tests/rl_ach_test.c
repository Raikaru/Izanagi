/* Recomp Achievements (RecompLauncher's own achievement system, memory rules only; docs/platform/recomp_achievements.md): the port's side of
 * third_party/rl_achievements against a fake launcher, with the real library, the real rcheevos runtime and the real guest block; no network, no window, no game file.
 *
 * What it proves:
 *   - started without a launcher (no RL_SESSION) the library connects to nothing and does nothing: no hello, no reads, no unlock, while the game keeps ticking;
 *   - a run the gate refuses (the same rules as RetroAchievements: Hard mode, a gameplay mod, Golden, a harness) never starts the library: the fake launcher is
 *     listening and never hears from the process, nothing is read or evaluated;
 *   - started by a launcher (the session in RL_SESSION: a named pipe on Windows, a Unix socket or the Android-style tcp:<port>:<key> elsewhere) it says hello with the
 *     console "ps2", the game id and the version (a leading 'v' dropped) and that it has memory;
 *   - the launcher's list runs on PS2 System RAM through the one shared reader (p4ra_mem_read): a byte rule fires once, only after it was false for a frame, a rule that
 *     the list says is already unlocked stays quiet, a hit count of 30 fires after exactly 15 game ticks (two evaluations per tick), a rule that does not parse and a rule on
 *     the kernel area are reported broken and never fire (the kernel read is refused and counted), a leaderboard starts and submits its value, and the rich presence
 *     line ("Now playing") follows the game's memory;
 *   - a sub-tick update (ticks 0) evaluates nothing; a save loaded tells the launcher; the unlock callback counts what the library reported;
 *   - shutdown ends the session and the game goes on without it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#endif

#include "guest_test.h"
#include "../src/platform/ra/p4ra_mem.h"
#include "../src/platform/ra/p4rl.h"
#include "rl_achievements.h"

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "rl_ach_test: %s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);    \
            exit(1);                                                                                 \
        }                                                                                            \
    } while (0)

#define RAM_BASE 0x00200000u
#define ADDR_LEVEL (RAM_BASE + 0x00u)
#define ADDR_HITS (RAM_BASE + 0x10u)
#define ADDR_DONE (RAM_BASE + 0x20u)
#define ADDR_BOARD (RAM_BASE + 0x30u)
#define ADDR_SCORE (RAM_BASE + 0x34u)

static uint8_t *ram(uint32_t address)
{
    return (uint8_t *)P4_G2H(address);
}

static void sleep_ms(unsigned ms)
{
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts;

    ts.tv_sec = ms / 1000u;
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    char text[300];

    SetEnvironmentVariableA(name, value);
    snprintf(text, sizeof text, "%s=%s", name, value != NULL ? value : "");
    _putenv(text);
#else
    if (value != NULL) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

/* ---- the fake launcher: one connection, one JSON object per line ---------------------------------------------------------------------------------- */

#define LINE_MAX_COUNT 4096
static char lines[LINE_MAX_COUNT][512];
static int line_count, line_read;

static char inbuf[1 << 16];
static size_t inlen;

static void inbuf_add(const char *data, size_t n)
{
    char *nl;

    CHECK(inlen + n <= sizeof inbuf);
    memcpy(inbuf + inlen, data, n);
    inlen += n;
    while ((nl = memchr(inbuf, '\n', inlen)) != NULL) {
        const size_t len = (size_t)(nl - inbuf);

        CHECK(line_count < LINE_MAX_COUNT);
        snprintf(lines[line_count++], sizeof lines[0], "%.*s", (int)(len < sizeof lines[0] - 1 ? len : sizeof lines[0] - 1), inbuf);
        memmove(inbuf, nl + 1, inlen - len - 1);
        inlen -= len + 1;
    }
}

#ifdef _WIN32
static HANDLE srv_pipe = INVALID_HANDLE_VALUE;
static OVERLAPPED srv_connect, srv_read;
static HANDLE srv_connect_event, srv_read_event;
static int srv_connected, srv_read_pending;
static char srv_chunk[4096];

static int srv_open(char *session, size_t cap)
{
    snprintf(session, cap, "rl_ach_test_%lu", (unsigned long)GetCurrentProcessId());
    {
        char path[300];

        snprintf(path, sizeof path, "\\\\.\\pipe\\%s", session);
        srv_pipe = CreateNamedPipeA(path, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0, NULL);
    }
    if (srv_pipe == INVALID_HANDLE_VALUE) {
        return -1;
    }
    srv_connect_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    srv_read_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    memset(&srv_connect, 0, sizeof srv_connect);
    srv_connect.hEvent = srv_connect_event;
    srv_connected = srv_read_pending = 0;
    if (ConnectNamedPipe(srv_pipe, &srv_connect)) {
        srv_connected = 1;
    } else if (GetLastError() == ERROR_PIPE_CONNECTED) {
        srv_connected = 1;
    } else if (GetLastError() != ERROR_IO_PENDING) {
        return -1;
    }
    return 0;
}

/* Services the connection without waiting: accepts, collects what the game wrote. */
static void srv_service(void)
{
    DWORD n;

    if (!srv_connected) {
        if (GetOverlappedResult(srv_pipe, &srv_connect, &n, FALSE)) {
            srv_connected = 1;
        } else {
            return;
        }
    }
    for (;;) {
        if (!srv_read_pending) {
            memset(&srv_read, 0, sizeof srv_read);
            srv_read.hEvent = srv_read_event;
            ResetEvent(srv_read_event);
            if (ReadFile(srv_pipe, srv_chunk, sizeof srv_chunk, &n, &srv_read)) {
                if (n != 0) {
                    inbuf_add(srv_chunk, n);
                }
                continue;
            }
            if (GetLastError() != ERROR_IO_PENDING) {
                srv_connected = 0; /* the client left */
                return;
            }
            srv_read_pending = 1;
        }
        if (!GetOverlappedResult(srv_pipe, &srv_read, &n, FALSE)) {
            if (GetLastError() == ERROR_IO_INCOMPLETE) {
                return;
            }
            srv_read_pending = 0;
            srv_connected = 0;
            return;
        }
        srv_read_pending = 0;
        if (n != 0) {
            inbuf_add(srv_chunk, n);
        }
    }
}

static int srv_accepted(void)
{
    return srv_connected;
}

static void srv_send(const char *text)
{
    OVERLAPPED ov;
    DWORD n = 0;
    HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL);

    memset(&ov, 0, sizeof ov);
    ov.hEvent = ev;
    if (!WriteFile(srv_pipe, text, (DWORD)strlen(text), &n, &ov)) {
        CHECK(GetLastError() == ERROR_IO_PENDING);
        CHECK(GetOverlappedResult(srv_pipe, &ov, &n, TRUE));
    }
    CloseHandle(ev);
}

static void srv_close(void)
{
    if (srv_pipe != INVALID_HANDLE_VALUE) {
        CancelIo(srv_pipe);
        CloseHandle(srv_pipe);
        srv_pipe = INVALID_HANDLE_VALUE;
    }
    if (srv_connect_event != NULL) {
        CloseHandle(srv_connect_event);
        srv_connect_event = NULL;
    }
    if (srv_read_event != NULL) {
        CloseHandle(srv_read_event);
        srv_read_event = NULL;
    }
}

#define TRANSPORT_COUNT 1
static const char *transport_name(int kind)
{
    (void)kind;
    return "named pipe";
}
static int srv_open_kind(int kind, char *session, size_t cap)
{
    (void)kind;
    return srv_open(session, cap);
}
#else
static int srv_listen_fd = -1, srv_fd = -1;
static char srv_unix_path[128];
static char srv_key[40];
static int srv_key_seen;

#ifdef __ANDROID__
#define TRANSPORT_COUNT 1 /* the app's own channel: tcp:<port>:<key> */
#else
#define TRANSPORT_COUNT 2
#endif

static const char *transport_name(int kind)
{
    return kind == 0 ? "tcp:<port>:<key> (the Android launcher's channel)" : "Unix socket";
}

static int srv_open_kind(int kind, char *session, size_t cap)
{
    srv_fd = -1;
    srv_key_seen = 0;
    inlen = 0;
    if (kind == 0) {
        struct sockaddr_in sa;
        socklen_t sl = sizeof sa;

        srv_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (srv_listen_fd < 0) {
            return -1;
        }
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET;
        sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sa.sin_port = 0;
        if (bind(srv_listen_fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(srv_listen_fd, 1) != 0 || getsockname(srv_listen_fd, (struct sockaddr *)&sa, &sl) != 0) {
            return -1;
        }
        snprintf(srv_key, sizeof srv_key, "k%u-test-key", (unsigned)getpid());
        snprintf(session, cap, "tcp:%u:%s", (unsigned)ntohs(sa.sin_port), srv_key);
    } else {
        struct sockaddr_un su;

        srv_key[0] = '\0';
        snprintf(srv_unix_path, sizeof srv_unix_path, "rl_ach_test_%u.sock", (unsigned)getpid());
        unlink(srv_unix_path);
        srv_listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (srv_listen_fd < 0) {
            return -1;
        }
        memset(&su, 0, sizeof su);
        su.sun_family = AF_UNIX;
        snprintf(su.sun_path, sizeof su.sun_path, "%s", srv_unix_path);
        if (bind(srv_listen_fd, (struct sockaddr *)&su, sizeof su) != 0 || listen(srv_listen_fd, 1) != 0) {
            return -1;
        }
        snprintf(session, cap, "%s", srv_unix_path);
    }
    fcntl(srv_listen_fd, F_SETFL, fcntl(srv_listen_fd, F_GETFL) | O_NONBLOCK);
    return 0;
}

static void srv_service(void)
{
    char chunk[4096];

    if (srv_fd < 0) {
        srv_fd = accept(srv_listen_fd, NULL, NULL);
        if (srv_fd < 0) {
            return;
        }
        fcntl(srv_fd, F_SETFL, fcntl(srv_fd, F_GETFL) | O_NONBLOCK);
    }
    for (;;) {
        const ssize_t r = recv(srv_fd, chunk, sizeof chunk, 0);

        if (r <= 0) {
            return;
        }
        inbuf_add(chunk, (size_t)r);
    }
}

static int srv_accepted(void)
{
    return srv_fd >= 0;
}

static void srv_send(const char *text)
{
    size_t off = 0, n = strlen(text);

    CHECK(srv_fd >= 0);
    while (off < n) {
        const ssize_t w = send(srv_fd, text + off, n - off, 0);

        if (w > 0) {
            off += (size_t)w;
        } else {
            CHECK(errno == EAGAIN || errno == EINTR);
            sleep_ms(1);
        }
    }
}

static void srv_close(void)
{
    if (srv_fd >= 0) {
        close(srv_fd);
        srv_fd = -1;
    }
    if (srv_listen_fd >= 0) {
        close(srv_listen_fd);
        srv_listen_fd = -1;
    }
    if (srv_unix_path[0] != '\0') {
        unlink(srv_unix_path);
        srv_unix_path[0] = '\0';
    }
}
#endif

/* The Android-style session's first line is the key the launcher made for this start; it is not a message. */
static void drop_key_line(void)
{
#ifndef _WIN32
    if (srv_key[0] != '\0' && !srv_key_seen && line_count > 0) {
        CHECK(strcmp(lines[0], srv_key) == 0);
        memmove(lines[0], lines[1], (size_t)(line_count - 1) * sizeof lines[0]);
        line_count--;
        srv_key_seen = 1;
    }
#endif
}

static void service(void)
{
    srv_service();
    drop_key_line();
}

/* How many messages of type `type` arrived so far (a fragment of the line: "\"t\":\"unlock\""), and the first/last such line. */
static int count_of(const char *needle)
{
    int i, n = 0;

    for (i = 0; i < line_count; i++) {
        if (strstr(lines[i], needle) != NULL) {
            n++;
        }
    }
    return n;
}

static const char *last_of(const char *needle)
{
    int i;

    for (i = line_count - 1; i >= 0; i--) {
        if (strstr(lines[i], needle) != NULL) {
            return lines[i];
        }
    }
    return NULL;
}

/* One game update of `ticks` PS2 ticks, then the launcher's side gets a look. */
static void update(int ticks)
{
    p4rl_after_update(ticks);
    service();
}

static void updates(int count, int ticks)
{
    int i;

    for (i = 0; i < count; i++) {
        update(ticks);
    }
}

/* Waits (up to ~3 s) for `want` messages containing `needle`. `pump` > 0 runs that many ticks of update each round (the library reads the launcher's messages
 * from its per-tick call); 0 only looks at what the library already sent (it writes at once, without waiting). */
static int wait_for(const char *needle, int want, int pump)
{
    int i;

    for (i = 0; i < 600 && count_of(needle) < want; i++) {
        if (pump > 0) {
            update(pump);
        } else {
            service();
        }
        sleep_ms(5);
    }
    return count_of(needle) >= want;
}

static void reset_run(void)
{
    line_count = line_read = 0;
    inlen = 0;
    memset(ram(RAM_BASE), 0, 0x100);
}

/* ---- the scenarios ----------------------------------------------------------------------------------------------------------------------------- */

static void test_no_launcher(void)
{
    const P4RlStats *s;

    set_env("RL_SESSION", NULL);
    set_env("RL_ACH_TEST", NULL);
    reset_run();
    CHECK(!p4rl_active());
    p4rl_after_update(3); /* before start: nothing */
    CHECK(p4rl_stats()->frames == 0);
    CHECK(p4rl_start(NULL, "izanagi", "v1.2.3") == 1);
    s = p4rl_stats();
    CHECK(p4rl_active() && !p4rl_connected() && !rl_ach_connected());
    p4rl_after_update(5); /* ticks still count: two evaluations per tick */
    CHECK(s->frames == 10);
    p4rl_after_update(0);
    p4rl_after_update(-1);
    CHECK(s->frames == 10);
    CHECK(s->reads == 0 && s->unmapped_reads == 0 && s->unlocks == 0); /* no list, no launcher: no memory was looked at */
    p4rl_save_loaded();                                                 /* nowhere to go: no crash */
    p4rl_stop();
    CHECK(!p4rl_active());
    p4rl_after_update(2); /* after stop: nothing */
    CHECK(p4rl_stats()->frames == 10);
}

static void test_refused(int kind)
{
    char session[200];
    const uint64_t frames0 = p4rl_stats()->frames, reads0 = p4rl_stats()->reads;
    int i;

    reset_run();
    set_env("RL_ACH_TEST", NULL);
    CHECK(srv_open_kind(kind, session, sizeof session) == 0);
    set_env("RL_SESSION", session);
    /* every refusal text the gate can give is a reason: the library is not touched */
    CHECK(p4rl_start("RetroAchievements is off in Hard mode (it changes the game)", "izanagi", "v1.2.3") == 0);
    CHECK(!p4rl_active());
    CHECK(p4rl_start("RetroAchievements is off while mods are enabled (they can change the game)", "izanagi", "v1.2.3") == 0);
    CHECK(!p4rl_active());
    for (i = 0; i < 40; i++) {
        p4rl_after_update(1);
        service();
        sleep_ms(2);
    }
    CHECK(!srv_accepted()); /* the launcher never heard from this process */
    CHECK(line_count == 0);
    CHECK(p4rl_stats()->frames == frames0 && p4rl_stats()->reads == reads0);
    p4rl_stop();
    srv_close();
    set_env("RL_SESSION", NULL);
}

static const char *kList =
    "{\"t\":\"list\",\"achievements\":["
    "{\"id\":1,\"trigger\":\"0xH00200000=3\"},"
    "{\"id\":2,\"trigger\":\"0xH00000100=1\"},"
    "{\"id\":3,\"trigger\":\"0xH00200010=7.30.\"},"
    "{\"id\":4,\"trigger\":\"0xH00200020=1\"},"
    "{\"id\":5,\"trigger\":\"this is not a rule\"},"
    "{\"id\":6,\"title\":\"no trigger: an events achievement\",\"event\":\"x\"},"
    "{\"id\":7,\"trigger\":\"0xH00000100=0\"}"
    "],\"unlocked\":[4],"
    "\"leaderboards\":[{\"id\":9,\"mem\":\"STA:0xH00200030=1::CAN:0xH00200030=2::SUB:0xH00200030=3::VAL:0xH00200034\"}],"
    "\"rich_presence\":\"Display:\\nLevel @Number(0xH00200000)\\n\"}\n";

static void test_launcher(int kind)
{
    char session[200];
    const P4RlStats *s;
    int i, hits_at = -1;

    reset_run();
    set_env("RL_ACH_TEST", NULL);
    CHECK(srv_open_kind(kind, session, sizeof session) == 0);
    set_env("RL_SESSION", session);
    CHECK(p4rl_start(NULL, "izanagi", "v1.2.3") == 1);
    s = p4rl_stats();
    CHECK(p4rl_active());
    /* the hello: the console, the memory, our id and the release without its 'v' */
    CHECK(wait_for("\"t\":\"hello\"", 1, 0));
    {
        const char *hello = last_of("\"t\":\"hello\"");

        CHECK(strstr(hello, "\"sdk\":1") != NULL);
        CHECK(strstr(hello, "\"console\":\"ps2\"") != NULL);
        CHECK(strstr(hello, "\"memory\":true") != NULL);
        CHECK(strstr(hello, "\"game\":\"izanagi\"") != NULL);
        CHECK(strstr(hello, "\"version\":\"1.2.3\"") != NULL);
    }
    CHECK(p4rl_connected());
    CHECK(s->reads == 0); /* nothing is read until the launcher sends rules */

    /* the list: 5 does not parse, 4 is already unlocked, 6 has no rule, 2 and 7 read the kernel area; 1 and 3 run */
    srv_send(kList);
    CHECK(wait_for("\"t\":\"list_ok\"", 1, 1));
    {
        const char *ok = last_of("\"t\":\"list_ok\"");

        CHECK(strstr(ok, "\"rules\":4") != NULL && strstr(ok, "\"boards\":1") != NULL && strstr(ok, "\"presence\":true") != NULL);
    }
    CHECK(count_of("\"t\":\"broken\",\"id\":5") == 1);
    CHECK(count_of("\"t\":\"broken\",\"id\":5") == 1 && strstr(last_of("\"t\":\"broken\",\"id\":5"), "didn't parse") != NULL);

    /* the rules on the kernel area (2: "= 1", 7: "= 0", which invented data would satisfy) were checked when the list arrived: the read is refused, counted, and both rules
     * are switched off and reported broken, once; neither ever fires */
    CHECK(s->reads > 0 && s->unmapped_reads > 0 && s->first_unmapped == 0x100u);
    CHECK(count_of("\"t\":\"broken\",\"id\":2") == 1 && count_of("\"t\":\"broken\",\"id\":7") == 1);
    CHECK(s->unlocks == 0);
    updates(3, 1);
    CHECK(count_of("\"t\":\"broken\",\"id\":2") == 1 && count_of("\"t\":\"broken\",\"id\":7") == 1);
    CHECK(count_of("\"t\":\"unlock\"") == 0);

    /* rule 3 needs 30 evaluations with the byte at 7: 14 ticks are 28 evaluations, the 15th tick reaches 30 */
    *ram(ADDR_HITS) = 7;
    for (i = 1; i <= 20 && hits_at < 0; i++) {
        int settle;

        update(1);
        /* the library writes the unlock inside the update; its delivery over the loopback socket can lag a few milliseconds on a loaded runner
         * (the macOS arm64 CI run of v0.1.8 failed here), so each tick gets up to 50 ms for the line to arrive before the next tick is run */
        for (settle = 0; settle < 10 && count_of("\"t\":\"unlock\",\"id\":3") == 0; settle++) {
            sleep_ms(5);
            service();
        }
        if (count_of("\"t\":\"unlock\",\"id\":3") != 0) {
            hits_at = i;
        }
    }
    CHECK(hits_at == 15);
    updates(20, 1);
    CHECK(count_of("\"t\":\"unlock\",\"id\":3") == 1);

    /* a sub-tick update evaluates nothing, and the rule on the already-unlocked 4 stays quiet whatever the memory says */
    {
        const uint64_t frames = s->frames, reads = s->reads;

        *ram(ADDR_DONE) = 1;
        update(0);
        update(0);
        CHECK(s->frames == frames && s->reads == reads);
        updates(5, 1);
        CHECK(count_of("\"t\":\"unlock\",\"id\":4") == 0);
    }

    /* rule 1: the level byte becomes 3. Each rule has to be false for a frame first (it has been), then it fires once and not again */
    CHECK(count_of("\"t\":\"unlock\",\"id\":1") == 0);
    *ram(ADDR_LEVEL) = 3;
    updates(2, 1);
    CHECK(wait_for("\"t\":\"unlock\",\"id\":1", 1, 0));
    CHECK(count_of("\"t\":\"unlock\",\"id\":1") == 1);
    updates(10, 1);
    *ram(ADDR_LEVEL) = 0;
    updates(2, 1);
    *ram(ADDR_LEVEL) = 3;
    updates(4, 1);
    CHECK(count_of("\"t\":\"unlock\",\"id\":1") == 1);
    CHECK(s->unlocks == 2); /* 1 and 3: the library's own callback counted the same */

    /* the leaderboard: start when the board byte is 1, submit its value when it is 3 */
    *ram(ADDR_SCORE) = 42;
    *ram(ADDR_BOARD) = 1;
    updates(3, 1);
    CHECK(wait_for("\"t\":\"lboard_start\",\"id\":9", 1, 0));
    *ram(ADDR_BOARD) = 3;
    updates(3, 1);
    CHECK(wait_for("\"t\":\"lboard\",\"id\":9,\"value\":42", 1, 0));

    /* "Now playing": the rich presence line is sent when it changes (checked about every 5 s of evaluations) */
    updates(160, 1);
    CHECK(wait_for("\"t\":\"presence\",\"text\":\"Level 3\"", 1, 0));

    /* a save was loaded: the launcher hears it (Casual window after it) */
    p4rl_save_loaded();
    CHECK(wait_for("\"t\":\"save_loaded\"", 1, 0));

    /* the launcher's memory viewer: peek reads through the same view, the kernel area is refused */
    *ram(RAM_BASE + 0x40u) = 0xAB;
    srv_send("{\"t\":\"peek\",\"address\":2097216,\"size\":2,\"seq\":7}\n");
    CHECK(wait_for("\"t\":\"mem\",\"seq\":7,\"hex\":\"ab", 1, 1));

    /* shutdown: the session ends, the game goes on */
    p4rl_stop();
    CHECK(!p4rl_active() && !rl_ach_connected());
    {
        const int before = line_count;

        p4rl_after_update(5);
        service();
        CHECK(line_count == before);
    }
    srv_close();
    set_env("RL_SESSION", NULL);
}

static void test_memory_view(void)
{
    uint8_t buf[8];

    memset(ram(RAM_BASE), 0x5A, 8);
    CHECK(p4ra_mem_read(RAM_BASE, buf, 4) == 4 && buf[0] == 0x5A);
    CHECK(p4ra_mem_read(P4RA_RAM_FIRST - 1u, buf, 1) == 0);    /* the kernel area */
    CHECK(p4ra_mem_read(0, buf, 1) == 0);
    CHECK(p4ra_mem_read(P4RA_SCRATCHPAD_FIRST, buf, 1) == 0);  /* the scratchpad */
    CHECK(p4ra_mem_read(P4RA_RAM_LAST, buf, 2) == 0);          /* straddles the top */
    CHECK(p4ra_mem_read(P4RA_RAM_FIRST, buf, 0) == 0);         /* nothing asked */
    CHECK(p4ra_mem_read(0xFFFFFFFFu, buf, 2) == 0);            /* the end of the address space does not wrap */
}

int main(void)
{
    int kind;

    if (p4t_guest_map(RAM_BASE, 0x200000u) != 0) {
        fprintf(stderr, "rl_ach_test: no guest memory\n");
        return 77;
    }
    test_memory_view();
    test_no_launcher();
    for (kind = 0; kind < TRANSPORT_COUNT; kind++) {
        fprintf(stderr, "rl_ach_test: transport %s\n", transport_name(kind));
        test_refused(kind);
        test_launcher(kind);
    }
    fprintf(stderr, "rl_ach_test: ok\n");
    return 0;
}
