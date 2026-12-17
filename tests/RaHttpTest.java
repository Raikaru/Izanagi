package org.p4pc.game;

import com.sun.net.httpserver.HttpServer;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;

/** The RetroAchievements transport of the Android app (RaHttp): a POST with the game's User-Agent, the answer as status + body, error statuses, refusals, no redirects. Needs no device or network. */
final class RaHttpTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static int status(byte[] answer) {
        return ((answer[0] & 0xff) << 24) | ((answer[1] & 0xff) << 16) | ((answer[2] & 0xff) << 8) | (answer[3] & 0xff);
    }

    private static String body(byte[] answer) {
        return new String(answer, 4, answer.length - 4, StandardCharsets.UTF_8);
    }

    static volatile String seenMethod = "", seenAgent = "", seenType = "", seenBody = "";

    public static void main(String[] args) throws Exception {
        final HttpServer server = HttpServer.create(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), 0), 0);
        server.createContext("/dorequest.php", exchange -> {
            seenMethod = exchange.getRequestMethod();
            seenAgent = exchange.getRequestHeaders().getFirst("User-Agent");
            seenType = exchange.getRequestHeaders().getFirst("Content-Type");
            try (InputStream in = exchange.getRequestBody()) {
                seenBody = new String(in.readAllBytes(), StandardCharsets.UTF_8);
            }
            final byte[] answer = "{\"Success\":true}".getBytes(StandardCharsets.UTF_8);
            exchange.sendResponseHeaders(200, answer.length);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(answer);
            }
        });
        server.createContext("/missing", exchange -> {
            final byte[] answer = "{\"Success\":false,\"Error\":\"Unknown game\"}".getBytes(StandardCharsets.UTF_8);
            exchange.sendResponseHeaders(404, answer.length);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(answer);
            }
        });
        server.createContext("/maintenance", exchange -> {
            exchange.sendResponseHeaders(503, -1);
            exchange.close();
        });
        server.createContext("/moved", exchange -> {
            exchange.getResponseHeaders().add("Location", "http://127.0.0.1/elsewhere");
            exchange.sendResponseHeaders(302, -1);
            exchange.close();
        });
        server.createContext("/big", exchange -> {
            final byte[] answer = new byte[5000];
            exchange.sendResponseHeaders(200, answer.length);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(answer);
            }
        });
        server.start();
        final String base = "http://127.0.0.1:" + server.getAddress().getPort();
        try {
            // a POST: the user agent, the content type and the body arrive as given; the answer is the status and the body
            byte[] answer = RaHttp.request(base + "/dorequest.php", "r=login2&u=Tester&t=TOKEN", "application/x-www-form-urlencoded", "Izanagi/0.1.8 (Android) rcheevos/12.5", true, RaHttp.MAX_BODY);
            check(answer != null && status(answer) == 200 && body(answer).equals("{\"Success\":true}"), "a POST is answered with status and body");
            check(seenMethod.equals("POST") && seenAgent.equals("Izanagi/0.1.8 (Android) rcheevos/12.5") && seenType.equals("application/x-www-form-urlencoded"), "method, agent, type");
            check(seenBody.equals("r=login2&u=Tester&t=TOKEN"), "the body arrives as given");
            // a GET when there is no body; a missing content type defaults
            answer = RaHttp.request(base + "/dorequest.php", null, null, "Izanagi/test", true, RaHttp.MAX_BODY);
            check(answer != null && status(answer) == 200 && seenMethod.equals("GET"), "a GET without a body");
            answer = RaHttp.request(base + "/dorequest.php", "a=1", null, "Izanagi/test", true, RaHttp.MAX_BODY);
            check(answer != null && seenType.equals("application/x-www-form-urlencoded"), "the default content type");
            // an error status still brings its body: RetroAchievements says why in it
            answer = RaHttp.request(base + "/missing", "r=patch", "application/x-www-form-urlencoded", "Izanagi/test", true, RaHttp.MAX_BODY);
            check(answer != null && status(answer) == 404 && body(answer).contains("Unknown game"), "a 404 keeps its body");
            answer = RaHttp.request(base + "/maintenance", "r=ping", "application/x-www-form-urlencoded", "Izanagi/test", true, RaHttp.MAX_BODY);
            check(answer != null && status(answer) == 503 && answer.length == 4, "a 503 without a body is the status alone");
            // a redirect is not followed: its status is the answer
            answer = RaHttp.request(base + "/moved", "r=ping", "application/x-www-form-urlencoded", "Izanagi/test", true, RaHttp.MAX_BODY);
            check(answer != null && status(answer) == 302, "no redirect is followed");
            // too large an answer: none
            check(RaHttp.request(base + "/big", "r=ping", "application/x-www-form-urlencoded", "Izanagi/test", true, 1000) == null, "an oversized answer is refused");
            check(RaHttp.request(base + "/big", "r=ping", "application/x-www-form-urlencoded", "Izanagi/test", true, 5000) != null, "exactly the limit is fine");
        } finally {
            server.stop(0);
        }
        // refusals: plain http (the game never sets the loopback flag), another scheme, a bad agent, an oversized post
        check(RaHttp.request("http://retroachievements.org/dorequest.php", "r=ping", "x", "Izanagi/test") == null, "plain http is refused");
        check(RaHttp.request("http://127.0.0.1:1/dorequest.php", "r=ping", "x", "Izanagi/test") == null, "loopback http is refused without the test flag");
        check(RaHttp.request("file:///etc/passwd", null, null, "Izanagi/test") == null, "another scheme is refused");
        check(RaHttp.request("https://retroachievements.org/dorequest.php", "r=ping", "x", "Izanagi/test\nX-Evil: 1") == null, "a header split in the agent is refused");
        check(RaHttp.request("https://retroachievements.org/dorequest.php", "r=ping", "x", "") == null, "no agent is refused");
        check(RaHttp.request(null, null, null, "Izanagi/test") == null, "no url");
        final StringBuilder big = new StringBuilder();
        for (int i = 0; i < RaHttp.MAX_POST + 1; i++) big.append('a');
        check(RaHttp.request("https://retroachievements.org/dorequest.php", big.toString(), "x", "Izanagi/test") == null, "an oversized post is refused");
        // no answer: nothing listens on the port the server had
        check(RaHttp.request("http://127.0.0.1:1/dorequest.php", "r=ping", "x", "Izanagi/test", true, RaHttp.MAX_BODY) == null, "a refused connection is no answer");
        System.out.println("RaHttpTest: ok");
    }
}
