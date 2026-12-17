/* p4vk: exit guard. A process that dies while GPU submissions are still pending leaks about 8 KB of kernel non-paged pool per pending submission on Windows
 * (dxgkrnl; measured: TerminateProcess with the device alive leaked 11,957 of 11,968 pending, vkDestroyDevice after a wait leaked none). So every way out of a
 * process that has a Vulkan device open must drain the queue first:
 *   - p4vk_close (normal end, error returns of p4vk_open): vkDeviceWaitIdle, destroy everything, device and instance;
 *   - atexit: closes a backend nobody closed (exit() from anywhere);
 *   - SIGINT / SIGTERM / SIGBREAK / console-control events (Ctrl-C, Ctrl-Break, window close, logoff, shutdown): they only SET A FLAG
 *     (p4vk_stop_requested); the owner of the backend (the game's swap, the trace player's loop) notices it and tears down on its own thread. The Windows
 *     console handler additionally waits a few seconds for that teardown and, when none happens, drains the queue itself (vkDeviceWaitIdle) before the process
 *     is ended;
 *   - crashes and abort(): a best-effort vkDeviceWaitIdle before the default action (unhandled-exception filter, SIGSEGV/SIGABRT/...), then the previous handler;
 *   - P4VK_STOP_FILE=<path>: the flag is also set when the file exists (polled, so a harness can stop a console-only player without a signal), and
 *     P4VK_STOP_STDIN=1 sets it when standard input reaches end of file.
 * A harness must never TerminateProcess / os._exit a Vulkan process: ask it to stop with one of the above first (soft stop). */
#include "p4vk_int.h"
#include "p4pc/hostpath.h"

#include <signal.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

static volatile int sStop;
static volatile int sInEmergency;
static int sInstalled;
static const char *sStopFile;

/* Drains the queue of whatever device is open, from any context (a signal handler, another thread, a crash). Nothing is destroyed: the point is that no
 * submission is pending when the process goes away. */
void p4vk_emergency_idle(void)
{
    if (sInEmergency) {
        return;
    }
    sInEmergency = 1;
    if (P4V.dev != VK_NULL_HANDLE && vkDeviceWaitIdle != NULL) {
        vkDeviceWaitIdle(P4V.dev);
    }
    sInEmergency = 0;
}

int p4vk_stop_requested(void)
{
    static unsigned polls;

    if (sStop) {
        return 1;
    }
    if (sStopFile != NULL && (++polls & 7u) == 0) {
        FILE *f = p4_host_fopen(sStopFile, "rb");

        if (f != NULL) {
            fclose(f);
            sStop = 1;
        }
    }
    return sStop;
}

void p4vk_request_stop(void)
{
    sStop = 1;
}

static void atexit_close(void)
{
    if (P4V.dev != VK_NULL_HANDLE || P4V.inst != VK_NULL_HANDLE) {
        p4vk_close();
    }
}

#ifdef _WIN32
static void (*sPrevSig[3])(int);
static const int kSigs[3] = {SIGINT, SIGTERM, SIGBREAK};

static void on_signal(int sig)
{
    int i;

    sStop = 1;
    signal(sig, on_signal);
    for (i = 0; i < 3; i++) {
        if (kSigs[i] == sig && sPrevSig[i] != SIG_DFL && sPrevSig[i] != SIG_IGN && sPrevSig[i] != SIG_ERR && sPrevSig[i] != on_signal) {
            sPrevSig[i](sig); /* SDL's own handler turns it into a quit event */
        }
    }
}

static BOOL WINAPI on_console(DWORD ev)
{
    int waited;

    (void)ev;
    sStop = 1;
    for (waited = 0; waited < 40 && (P4V.dev != VK_NULL_HANDLE); waited++) { /* up to 4 s for the owner to tear down */
        Sleep(100);
    }
    if (P4V.dev != VK_NULL_HANDLE) {
        p4vk_emergency_idle();
    }
    return ev == CTRL_C_EVENT || ev == CTRL_BREAK_EVENT ? TRUE : FALSE; /* TRUE: the program ends itself; FALSE: the default handler ends it now */
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *info)
{
    (void)info;
    p4vk_emergency_idle();
    return EXCEPTION_CONTINUE_SEARCH;
}

static void on_abort(int sig)
{
    p4vk_emergency_idle();
    signal(sig, SIG_DFL);
    raise(sig);
}

static void install_platform(void)
{
    int i;

    for (i = 0; i < 3; i++) {
        sPrevSig[i] = signal(kSigs[i], on_signal);
    }
    SetConsoleCtrlHandler(on_console, TRUE);
    SetUnhandledExceptionFilter(on_crash);
    signal(SIGABRT, on_abort);
}

static DWORD WINAPI stdin_watch(void *arg)
{
    char buf[256];
    DWORD got;
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);

    (void)arg;
    while (ReadFile(in, buf, sizeof buf, &got, NULL) && got != 0) {
    }
    sStop = 1;
    return 0;
}

static void start_stdin_watch(void)
{
    HANDLE t = CreateThread(NULL, 0, stdin_watch, NULL, 0, NULL);

    if (t != NULL) {
        CloseHandle(t);
    }
}
#else
static struct sigaction sPrevAct[16];
static int sCrashSigs[] = {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL};
static struct sigaction sPrevStop[2];
static const int kStopSigs[2] = {SIGINT, SIGTERM};

static void on_stop_signal(int sig)
{
    int i;

    sStop = 1;
    for (i = 0; i < 2; i++) {
        if (kStopSigs[i] == sig && sPrevStop[i].sa_handler != SIG_DFL && sPrevStop[i].sa_handler != SIG_IGN && sPrevStop[i].sa_handler != NULL &&
            !(sPrevStop[i].sa_flags & SA_SIGINFO)) {
            sPrevStop[i].sa_handler(sig);
        }
    }
}

static void on_crash_signal(int sig)
{
    size_t i;

    p4vk_emergency_idle();
    for (i = 0; i < sizeof sCrashSigs / sizeof sCrashSigs[0]; i++) {
        if (sCrashSigs[i] == sig) {
            sigaction(sig, &sPrevAct[i], NULL); /* the previous handler (or the default) takes it from here */
        }
    }
    raise(sig);
}

static void install_platform(void)
{
    struct sigaction sa;
    size_t i;

    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = on_stop_signal;
    for (i = 0; i < 2; i++) {
        sigaction(kStopSigs[i], &sa, &sPrevStop[i]);
    }
    sa.sa_handler = on_crash_signal;
    for (i = 0; i < sizeof sCrashSigs / sizeof sCrashSigs[0]; i++) {
        sigaction(sCrashSigs[i], &sa, &sPrevAct[i]);
    }
}

static void *stdin_watch(void *arg)
{
    char buf[256];

    (void)arg;
    while (read(0, buf, sizeof buf) > 0) {
    }
    sStop = 1;
    return NULL;
}

static void start_stdin_watch(void)
{
    pthread_t t;

    if (pthread_create(&t, NULL, stdin_watch, NULL) == 0) {
        pthread_detach(t);
    }
}
#endif

/* Called by p4vk_open: installs the hooks once per process. */
void p4vk_guard_install(void)
{
    const char *v;

    if (sInstalled) {
        return;
    }
    sInstalled = 1;
    sStop = 0;
    if ((v = getenv("P4VK_STOP_FILE")) != NULL && v[0] != 0) {
        sStopFile = v;
    }
    atexit(atexit_close);
    install_platform();
    if ((v = getenv("P4VK_STOP_STDIN")) != NULL && v[0] == '1') {
        start_stdin_watch();
    }
}
