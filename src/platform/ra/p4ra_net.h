/* The RetroAchievements transport (docs/platform/retroachievements.md): HTTPS POSTs on one worker thread, results handed back to the game thread through
 * the poll of the P4RaTransport it returns. It is the only network code RetroAchievements adds: no library is linked for it
 *   Windows        WinHTTP, loaded from the system folder when the first request is made
 *   Linux, macOS   the system `curl`, started without a shell, a clean environment and the request body on its STANDARD INPUT (a password or token never shows
 *                  in a process listing)
 *   Android        JNI to org.p4pc.game.P4Activity.raRequest (HttpURLConnection, android/app/src/main/java/org/p4pc/game/RaHttp.java)
 *   iOS            not yet: every request fails and the client retries/stays idle */
#ifndef P4PC_PLATFORM_RA_P4RA_NET_H
#define P4PC_PLATFORM_RA_P4RA_NET_H

#include <stddef.h>
#include "p4ra_core.h"

/* One blocking HTTPS request: POST when post_data is not NULL. Returns the HTTP status (200...), or -1 when no answer came (no network, no curl, a timeout, a
 * refused URL). The body (NUL terminated, at most max_bytes) is malloc'd into *body. The request is never logged. */
int p4ra_net_request(const char *url, const char *post_data, const char *content_type, const char *user_agent, char **body, size_t *length, size_t max_bytes);

/* The transport over p4ra_net_request on a worker thread (started by the first submit). */
void p4ra_net_transport(P4RaTransport *out);
/* Tells the worker to stop (it is never joined: the process is leaving). */
void p4ra_net_stop(void);

#endif
