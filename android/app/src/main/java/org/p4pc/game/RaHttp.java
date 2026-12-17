package org.p4pc.game;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.nio.charset.StandardCharsets;

/**
 * The RetroAchievements transport on Android (the desktop game does the same in C: src/platform/ra/p4ra_net.c; docs/platform/retroachievements.md). The game's network thread
 * calls P4Activity.raRequest, which calls this: one HTTPS request to retroachievements.org, a POST when there is a body, the game's own User-Agent, no redirects, no cookies,
 * ten seconds to connect and thirty to answer. The answer is the HTTP status as four big-endian bytes followed by the body (a 4xx or 5xx body is returned too: RetroAchievements
 * says why in it), or null when no answer came (offline, a refused URL, too large). Nothing is ever logged here: the body of a request carries the player's token or password.
 * Only the RetroAchievements switch of the game makes it run; there is no other caller. This file has no Android classes, so a host JDK tests it (tests/RaHttpTest.java).
 */
final class RaHttp {
    static final int CONNECT_MS = 10000;
    static final int READ_MS = 30000;
    static final int MAX_BODY = 16 << 20;
    static final int MAX_POST = 60000;

    private RaHttp() {}

    /** The request as the game makes it: https only, the default limits. */
    static byte[] request(String url, String post, String contentType, String userAgent) {
        return request(url, post, contentType, userAgent, false, MAX_BODY);
    }

    /** `allowLoopbackHttp` is for the host test only (http to 127.0.0.1); the game never sets it. */
    static byte[] request(String url, String post, String contentType, String userAgent, boolean allowLoopbackHttp, int maxBody) {
        HttpURLConnection connection = null;
        try {
            if (url == null || userAgent == null || userAgent.isEmpty() || userAgent.indexOf('\n') >= 0 || userAgent.indexOf('\r') >= 0) return null;
            final boolean https = url.startsWith("https://");
            if (!https && !(allowLoopbackHttp && url.startsWith("http://127.0.0.1"))) return null;
            final byte[] data = post != null ? post.getBytes(StandardCharsets.UTF_8) : null;
            if (data != null && data.length > MAX_POST) return null;
            connection = (HttpURLConnection) java.net.URI.create(url).toURL().openConnection();
            connection.setInstanceFollowRedirects(false);
            connection.setUseCaches(false);
            connection.setConnectTimeout(CONNECT_MS);
            connection.setReadTimeout(READ_MS);
            connection.setRequestProperty("User-Agent", userAgent);
            if (data != null) {
                connection.setRequestMethod("POST");
                connection.setDoOutput(true);
                connection.setRequestProperty("Content-Type", contentType != null && !contentType.isEmpty() ? contentType : "application/x-www-form-urlencoded");
                connection.setFixedLengthStreamingMode(data.length);
                try (OutputStream out = connection.getOutputStream()) {
                    out.write(data);
                }
            }
            final int status = connection.getResponseCode();
            final InputStream in = status >= 400 ? connection.getErrorStream() : connection.getInputStream();
            final ByteArrayOutputStream body = new ByteArrayOutputStream();
            if (in != null) {
                try (InputStream stream = in) {
                    final byte[] buffer = new byte[8192];
                    int n;
                    while ((n = stream.read(buffer)) > 0) {
                        if (body.size() + n > maxBody) return null;
                        body.write(buffer, 0, n);
                    }
                }
            }
            final byte[] answer = new byte[4 + body.size()];
            answer[0] = (byte) (status >>> 24);
            answer[1] = (byte) (status >>> 16);
            answer[2] = (byte) (status >>> 8);
            answer[3] = (byte) status;
            System.arraycopy(body.toByteArray(), 0, answer, 4, body.size());
            return answer;
        } catch (IOException | RuntimeException e) {
            return null;
        } finally {
            if (connection != null) connection.disconnect();
        }
    }
}
