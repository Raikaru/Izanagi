/* The RetroAchievements transport: see p4ra_net.h. */
#include "p4ra_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#define RA_NET_MAX_BODY (16u << 20)
#define RA_NET_QUEUE 32

/* ---- platform request -------------------------------------------------------------------------------------------------------------------- */

#if defined(_WIN32)

#include <windows.h>
#include <winhttp.h>

typedef HINTERNET(WINAPI *OpenFn)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
typedef HINTERNET(WINAPI *ConnectFn)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
typedef HINTERNET(WINAPI *OpenRequestFn)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
typedef BOOL(WINAPI *TimeoutsFn)(HINTERNET, int, int, int, int);
typedef BOOL(WINAPI *HeadersFn)(HINTERNET, LPCWSTR, DWORD, DWORD);
typedef BOOL(WINAPI *SendFn)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
typedef BOOL(WINAPI *ReceiveFn)(HINTERNET, LPVOID);
typedef BOOL(WINAPI *QueryFn)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
typedef BOOL(WINAPI *ReadFn)(HINTERNET, LPVOID, DWORD, LPDWORD);
typedef BOOL(WINAPI *CloseFn)(HINTERNET);
typedef BOOL(WINAPI *SetOptionFn)(HINTERNET, DWORD, LPVOID, DWORD);

static void *proc(HMODULE m, const char *name)
{
    return (void *)(void (*)(void))GetProcAddress(m, name);
}

static void widen(const char *s, wchar_t *out, size_t cap)
{
    size_t i = 0;

    for (; s[i] != '\0' && i + 1 < cap; i++) {
        out[i] = (wchar_t)(unsigned char)s[i];
    }
    out[i] = L'\0';
}

int p4ra_net_request(const char *url, const char *post_data, const char *content_type, const char *user_agent, char **body, size_t *length, size_t max_bytes)
{
    HMODULE dll;
    OpenFn open_session;
    ConnectFn connect;
    OpenRequestFn open_request;
    TimeoutsFn timeouts;
    HeadersFn headers;
    SendFn send;
    ReceiveFn receive;
    QueryFn query;
    ReadFn read;
    CloseFn close;
    SetOptionFn set_option;
    HINTERNET session = NULL, conn = NULL, request = NULL;
    wchar_t host[128], path[1024], agent[256], header[256];
    char head[256];
    const char *p;
    size_t hn = 0, pn = 0, cap = 0, len = 0;
    char *out = NULL;
    int rc = -1;
    DWORD status = 0, size = sizeof status, got;

    *body = NULL;
    *length = 0;
    if (strncmp(url, "https://", 8) != 0) {
        return -1;
    }
    p = url + 8;
    while (*p != '\0' && *p != '/' && hn + 1 < sizeof host / sizeof host[0]) {
        host[hn++] = (wchar_t)(unsigned char)*p++;
    }
    host[hn] = L'\0';
    while (*p != '\0' && pn + 1 < sizeof path / sizeof path[0]) {
        path[pn++] = (wchar_t)(unsigned char)*p++;
    }
    path[pn] = L'\0';
    if (hn == 0 || pn == 0 || *p != '\0') {
        return -1;
    }
    widen(user_agent, agent, sizeof agent / sizeof agent[0]);
    snprintf(head, sizeof head, "Content-Type: %s", content_type != NULL ? content_type : "application/x-www-form-urlencoded");
    widen(head, header, sizeof header / sizeof header[0]);
    dll = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dll == NULL) {
        return -1;
    }
    open_session = (OpenFn)proc(dll, "WinHttpOpen");
    connect = (ConnectFn)proc(dll, "WinHttpConnect");
    open_request = (OpenRequestFn)proc(dll, "WinHttpOpenRequest");
    timeouts = (TimeoutsFn)proc(dll, "WinHttpSetTimeouts");
    headers = (HeadersFn)proc(dll, "WinHttpAddRequestHeaders");
    send = (SendFn)proc(dll, "WinHttpSendRequest");
    receive = (ReceiveFn)proc(dll, "WinHttpReceiveResponse");
    query = (QueryFn)proc(dll, "WinHttpQueryHeaders");
    read = (ReadFn)proc(dll, "WinHttpReadData");
    close = (CloseFn)proc(dll, "WinHttpCloseHandle");
    set_option = (SetOptionFn)proc(dll, "WinHttpSetOption");
    if (!open_session || !connect || !open_request || !timeouts || !headers || !send || !receive || !query || !read || !close || !set_option) {
        FreeLibrary(dll);
        return -1;
    }
    session = open_session(agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == NULL) {
        session = open_session(agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (session != NULL) {
        timeouts(session, 10000, 10000, 15000, 20000);
        conn = connect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    }
    if (conn != NULL) {
        request = open_request(conn, post_data != NULL ? L"POST" : L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    }
    if (request != NULL) {
        DWORD no_cookies = WINHTTP_DISABLE_COOKIES;
        DWORD post_len = post_data != NULL ? (DWORD)strlen(post_data) : 0;

        set_option(request, WINHTTP_OPTION_DISABLE_FEATURE, &no_cookies, sizeof no_cookies);
        if (post_data != NULL) {
            headers(request, header, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        }
        if (send(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, post_data != NULL ? (LPVOID)post_data : WINHTTP_NO_REQUEST_DATA, post_len, post_len, 0) && receive(request, NULL) &&
            query(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
            rc = (int)status;
            for (;;) {
                if (len + 16385 > cap) {
                    size_t grown = cap == 0 ? 16384 + 1 : cap * 2;
                    char *bigger;

                    if (grown > max_bytes + 1) {
                        grown = max_bytes + 1;
                    }
                    if (len + 1 >= grown) {
                        rc = -1; /* over the limit: no answer */
                        break;
                    }
                    bigger = (char *)realloc(out, grown);
                    if (bigger == NULL) {
                        rc = -1;
                        break;
                    }
                    out = bigger;
                    cap = grown;
                }
                got = 0;
                if (!read(request, out + len, (DWORD)(cap - 1 - len > 16384 ? 16384 : cap - 1 - len), &got)) {
                    rc = -1;
                    break;
                }
                if (got == 0) {
                    break;
                }
                len += got;
            }
        }
    }
    if (request != NULL) close(request);
    if (conn != NULL) close(conn);
    if (session != NULL) close(session);
    FreeLibrary(dll);
    if (rc < 0 || out == NULL) {
        if (rc >= 0 && out == NULL) {
            out = (char *)calloc(1, 1);
        } else {
            free(out);
            return -1;
        }
    }
    out[len] = '\0';
    *body = out;
    *length = len;
    return rc;
}

#elif defined(__ANDROID__)

#include <jni.h>

/* Android: the request goes through the app (org.p4pc.game.P4Activity.raRequest, android/.../RaHttp.java: HttpURLConnection, the system's certificate store). The game's
 * network thread attaches to the VM through SDL_GetAndroidJNIEnv; the Java side answers with the HTTP status as four big-endian bytes followed by the body, or null. The app
 * class is found through the activity object (a native thread's FindClass cannot see app classes). Nothing here logs a URL, a body or the user agent. */
int p4ra_net_request(const char *url, const char *post_data, const char *content_type, const char *user_agent, char **body, size_t *length, size_t max_bytes)
{
    JNIEnv *env;
    jobject activity;
    jclass cls;
    jmethodID method;
    jstring jurl, jpost = NULL, jtype = NULL, jagent;
    jbyteArray answer;
    jsize n;
    int rc = -1;

    *body = NULL;
    *length = 0;
    if (strncmp(url, "https://", 8) != 0 || strchr(user_agent, '\n') != NULL || (post_data != NULL && strlen(post_data) > 60000u)) {
        return -1;
    }
    env = SDL_GetAndroidJNIEnv();
    if (env == NULL || (*env)->PushLocalFrame(env, 12) < 0) {
        return -1;
    }
    activity = SDL_GetAndroidActivity();
    cls = activity != NULL ? (*env)->GetObjectClass(env, activity) : NULL;
    method = cls != NULL ? (*env)->GetStaticMethodID(env, cls, "raRequest", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)[B") : NULL;
    if (method == NULL) {
        goto done;
    }
    jurl = (*env)->NewStringUTF(env, url);
    jagent = (*env)->NewStringUTF(env, user_agent);
    if (post_data != NULL) {
        jpost = (*env)->NewStringUTF(env, post_data);
        jtype = (*env)->NewStringUTF(env, content_type != NULL ? content_type : "application/x-www-form-urlencoded");
    }
    if (jurl == NULL || jagent == NULL || (post_data != NULL && (jpost == NULL || jtype == NULL))) {
        goto done;
    }
    answer = (jbyteArray)(*env)->CallStaticObjectMethod(env, cls, method, jurl, jpost, jtype, jagent);
    if ((*env)->ExceptionCheck(env) || answer == NULL) {
        goto done;
    }
    n = (*env)->GetArrayLength(env, answer);
    if (n >= 4 && (size_t)(n - 4) <= max_bytes) {
        jbyte head[4];
        char *out = (char *)malloc((size_t)(n - 4) + 1u);

        if (out != NULL) {
            int status;

            (*env)->GetByteArrayRegion(env, answer, 0, 4, head);
            if (n > 4) {
                (*env)->GetByteArrayRegion(env, answer, 4, n - 4, (jbyte *)out);
            }
            out[n - 4] = '\0';
            status = ((int)(unsigned char)head[0] << 24) | ((int)(unsigned char)head[1] << 16) | ((int)(unsigned char)head[2] << 8) | (int)(unsigned char)head[3];
            if (!(*env)->ExceptionCheck(env) && status > 0) {
                *body = out;
                *length = (size_t)(n - 4);
                rc = status;
            } else {
                free(out);
            }
        }
    }
done:
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }
    (*env)->PopLocalFrame(env, NULL);
    return rc;
}

#elif defined(__APPLE__) && TARGET_OS_IPHONE

int p4ra_net_request(const char *url, const char *post_data, const char *content_type, const char *user_agent, char **body, size_t *length, size_t max_bytes)
{
    (void)url;
    (void)post_data;
    (void)content_type;
    (void)user_agent;
    (void)max_bytes;
    *body = NULL;
    *length = 0;
    return -1; /* the launcher will carry the request (docs/platform/retroachievements.md, Android) */
}

#else

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __APPLE__
#include <crt_externs.h>
#define environ (*_NSGetEnviron())
#else
extern char **environ;
#endif

static char **clean_environment(void)
{
    size_t n = 0, o = 0;
    char **env;

    while (environ != NULL && environ[n] != NULL) {
        n++;
    }
    env = (char **)calloc(n + 1, sizeof *env);
    if (env == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < n; i++) {
        if (strncmp(environ[i], "LD_", 3) != 0 && strncmp(environ[i], "DYLD_", 5) != 0) {
            env[o++] = environ[i];
        }
    }
    return env;
}

int p4ra_net_request(const char *url, const char *post_data, const char *content_type, const char *user_agent, char **body, size_t *length, size_t max_bytes)
{
    int out_pipe[2], in_pipe[2];
    pid_t pid = -1;
    posix_spawn_file_actions_t actions;
    char **env;
    int spawned, status = 0, rc = -1, failed = 0;
    char type_header[160], agent_header[256];
    size_t cap = 0, len = 0;
    char *out = NULL;
    size_t post_len = post_data != NULL ? strlen(post_data) : 0;
    char *const argv[] = {"curl", "--silent", "--max-time", "30", "--connect-timeout", "10", "--proto", "=https", "--max-filesize", "16777216", "--write-out",
                          "\n%{http_code}", "--header", type_header, "--header", agent_header, "--data-binary", "@-", "--", (char *)url, NULL};
    char *const argv_get[] = {"curl", "--silent", "--max-time", "30", "--connect-timeout", "10", "--proto", "=https", "--max-filesize", "16777216", "--write-out",
                              "\n%{http_code}", "--header", agent_header, "--", (char *)url, NULL};

    *body = NULL;
    *length = 0;
    if (strncmp(url, "https://", 8) != 0 || post_len > 60000u || strchr(user_agent, '\n') != NULL) {
        return -1;
    }
    snprintf(type_header, sizeof type_header, "Content-Type: %s", content_type != NULL ? content_type : "application/x-www-form-urlencoded");
    snprintf(agent_header, sizeof agent_header, "User-Agent: %s", user_agent);
    if (pipe(out_pipe) != 0) {
        return -1;
    }
    if (pipe(in_pipe) != 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        return -1;
    }
    fcntl(out_pipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(in_pipe[1], F_SETFD, FD_CLOEXEC);
    env = clean_environment();
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out_pipe[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, in_pipe[0], STDIN_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    spawned = env != NULL ? posix_spawnp(&pid, "curl", &actions, NULL, post_data != NULL ? argv : argv_get, env) : -1;
    posix_spawn_file_actions_destroy(&actions);
    free(env);
    close(out_pipe[1]);
    close(in_pipe[0]);
    if (spawned != 0) {
        close(out_pipe[0]);
        close(in_pipe[1]);
        return -1; /* no curl */
    }
    {
        struct sigaction current;

        /* a curl that died before reading the body must not kill the game with SIGPIPE: ignore it unless the process already chose something */
        if (sigaction(SIGPIPE, NULL, &current) == 0 && current.sa_handler == SIG_DFL) {
            signal(SIGPIPE, SIG_IGN);
        }
    }
    if (post_data != NULL) {
        size_t sent = 0;

        while (sent < post_len) {
            ssize_t w = write(in_pipe[1], post_data + sent, post_len - sent);

            if (w < 0 && errno == EINTR) {
                continue;
            }
            if (w <= 0) {
                failed = 1;
                break;
            }
            sent += (size_t)w;
        }
    }
    close(in_pipe[1]); /* end of the body (curl reads the GET's /dev/null-less pipe as empty as well) */
    for (;;) {
        struct pollfd pfd = {out_pipe[0], POLLIN, 0};
        int ready = poll(&pfd, 1, 1000);

        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready < 0) {
            failed = 1;
            break;
        }
        if (ready > 0) {
            ssize_t got;

            if (len + 4097 > cap) {
                size_t grown = cap == 0 ? 8192 : cap * 2;
                char *bigger;

                if (grown > max_bytes + 64) {
                    grown = max_bytes + 64;
                }
                if (len + 1 >= grown) {
                    failed = 1;
                    kill(pid, SIGTERM);
                    break;
                }
                bigger = (char *)realloc(out, grown);
                if (bigger == NULL) {
                    failed = 1;
                    break;
                }
                out = bigger;
                cap = grown;
            }
            got = read(out_pipe[0], out + len, cap - 1 - len);
            if (got < 0 && errno == EINTR) {
                continue;
            }
            if (got <= 0) {
                break;
            }
            len += (size_t)got;
        }
    }
    close(out_pipe[0]);
    for (;;) {
        if (waitpid(pid, &status, 0) >= 0 || errno != EINTR) {
            break;
        }
    }
    if (!failed && out != NULL && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        /* The answer ends with "\n<status>": the --write-out. */
        size_t i = len;

        out[len] = '\0';
        while (i > 0 && out[i - 1] != '\n') {
            i--;
        }
        if (i > 0) {
            int code = atoi(out + i);

            len = i - 1;
            out[len] = '\0';
            rc = code > 0 ? code : -1;
        }
    }
    if (rc < 0) {
        free(out);
        return -1;
    }
    *body = out;
    *length = len;
    return rc;
}

#endif

/* ---- the worker -------------------------------------------------------------------------------------------------------------------------- */

typedef struct NetRequest {
    uint32_t id; /* 0: free */
    char *url, *post, *type, *agent;
} NetRequest;

typedef struct NetResult {
    uint32_t id; /* 0: free */
    int status;
    char *body;
    size_t length;
} NetResult;

static struct {
    SDL_Mutex *lock;
    SDL_Semaphore *wake;
    SDL_Thread *thread;
    NetRequest requests[RA_NET_QUEUE];
    NetResult results[RA_NET_QUEUE];
    int stop;
} N;

static char *dup_or_null(const char *s)
{
    size_t n;
    char *d;

    if (s == NULL) {
        return NULL;
    }
    n = strlen(s) + 1;
    d = (char *)malloc(n);
    if (d != NULL) {
        memcpy(d, s, n);
    }
    return d;
}

static void free_request(NetRequest *r)
{
    free(r->url);
    free(r->post);
    free(r->type);
    free(r->agent);
    memset(r, 0, sizeof *r);
}

static int worker(void *arg)
{
    (void)arg;
    for (;;) {
        NetRequest job;
        int i, have = 0, status;
        char *body = NULL;
        size_t length = 0;

        SDL_WaitSemaphore(N.wake);
        SDL_LockMutex(N.lock);
        if (N.stop) {
            SDL_UnlockMutex(N.lock);
            return 0;
        }
        memset(&job, 0, sizeof job);
        for (i = 0; i < RA_NET_QUEUE; i++) {
            if (N.requests[i].id != 0) {
                job = N.requests[i];
                memset(&N.requests[i], 0, sizeof N.requests[i]); /* the strings now belong to `job` */
                have = 1;
                break;
            }
        }
        SDL_UnlockMutex(N.lock);
        if (!have) {
            continue;
        }
        status = p4ra_net_request(job.url, job.post, job.type, job.agent, &body, &length, RA_NET_MAX_BODY);
        SDL_LockMutex(N.lock);
        for (i = 0; i < RA_NET_QUEUE; i++) {
            if (N.results[i].id == 0) {
                N.results[i].id = job.id;
                N.results[i].status = status;
                N.results[i].body = body;
                N.results[i].length = length;
                body = NULL;
                break;
            }
        }
        SDL_UnlockMutex(N.lock);
        free(body); /* no result slot: the request ages out in rc_client (it cannot happen with 32 slots and 64 requests at most... they are answered as they come) */
        free_request(&job);
    }
}

static int submit(void *user, uint32_t id, const char *url, const char *post_data, const char *content_type, const char *user_agent)
{
    int i, rc = -1;

    (void)user;
    if (N.lock == NULL) {
        N.lock = SDL_CreateMutex();
        N.wake = SDL_CreateSemaphore(0);
        if (N.lock == NULL || N.wake == NULL) {
            return -1;
        }
    }
    if (N.thread == NULL) {
        N.thread = SDL_CreateThread(worker, "p4ra", NULL);
        if (N.thread == NULL) {
            return -1;
        }
        SDL_DetachThread(N.thread);
    }
    SDL_LockMutex(N.lock);
    for (i = 0; i < RA_NET_QUEUE; i++) {
        if (N.requests[i].id == 0) {
            NetRequest *r = &N.requests[i];

            r->url = dup_or_null(url);
            r->post = dup_or_null(post_data);
            r->type = dup_or_null(content_type);
            r->agent = dup_or_null(user_agent);
            if (r->url == NULL || r->agent == NULL || (post_data != NULL && r->post == NULL)) {
                free_request(r);
            } else {
                r->id = id;
                rc = 0;
            }
            break;
        }
    }
    SDL_UnlockMutex(N.lock);
    if (rc == 0) {
        SDL_SignalSemaphore(N.wake);
    }
    return rc;
}

static void poll_results(void *user, P4RaCore *core)
{
    int i;

    (void)user;
    if (N.lock == NULL) {
        return;
    }
    for (i = 0; i < RA_NET_QUEUE; i++) {
        NetResult done;

        SDL_LockMutex(N.lock);
        done = N.results[i];
        memset(&N.results[i], 0, sizeof N.results[i]);
        SDL_UnlockMutex(N.lock);
        if (done.id != 0) {
            p4ra_core_complete(core, done.id, done.status, done.body, done.length);
            free(done.body);
        }
    }
}

void p4ra_net_transport(P4RaTransport *out)
{
    out->user = NULL;
    out->submit = submit;
    out->poll = poll_results;
}

void p4ra_net_stop(void)
{
    if (N.lock != NULL) {
        SDL_LockMutex(N.lock);
        N.stop = 1;
        SDL_UnlockMutex(N.lock);
        SDL_SignalSemaphore(N.wake);
    }
}
