package io.github.leonardroepcke.quill;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.util.Base64;
import java.util.List;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;

final class GitHttpServer implements AutoCloseable {
    final List<String> authorizations = new CopyOnWriteArrayList<>();
    private final HttpServer server;
    private final File root;
    private final String expected;
    private final String redirectTo;

    GitHttpServer(File root, String user, String token, String redirectTo) throws IOException {
        this.root = root;
        this.redirectTo = redirectTo;
        this.expected = "Basic " + Base64.getEncoder().encodeToString((user + ":" + token).getBytes(StandardCharsets.UTF_8));
        this.server = HttpServer.create(new InetSocketAddress(InetAddress.getLoopbackAddress(), 0), 0);
        server.createContext("/", this::handle);
        server.start();
    }

    String address(String host) {
        return "http://" + host + ":" + server.getAddress().getPort();
    }

    @Override
    public void close() {
        server.stop(0);
    }

    private void handle(HttpExchange exchange) throws IOException {
        try (exchange) {
            final String given = exchange.getRequestHeaders().getFirst("Authorization");
            if (given != null)
                authorizations.add(given);
            if (redirectTo != null) {
                exchange.getResponseHeaders().add("Location", redirectTo + exchange.getRequestURI());
                exchange.sendResponseHeaders(302, -1);
                return;
            }
            if (!expected.equals(given)) {
                exchange.getResponseHeaders().add("WWW-Authenticate", "Basic realm=\"git\"");
                exchange.sendResponseHeaders(401, -1);
                return;
            }
            answer(exchange, runBackend(exchange));
        }
    }

    private byte[] runBackend(HttpExchange exchange) throws IOException {
        final byte[] body = exchange.getRequestBody().readAllBytes();
        final ProcessBuilder builder = new ProcessBuilder("git", "http-backend");
        final Map<String, String> environment = builder.environment();
        environment.put("GIT_PROJECT_ROOT", root.getPath());
        environment.put("GIT_HTTP_EXPORT_ALL", "1");
        environment.put("REMOTE_USER", "tester");
        environment.put("REQUEST_METHOD", exchange.getRequestMethod());
        environment.put("PATH_INFO", exchange.getRequestURI().getPath());
        environment.put("CONTENT_LENGTH", String.valueOf(body.length));
        putHeader(environment, "QUERY_STRING", exchange.getRequestURI().getQuery());
        putHeader(environment, "CONTENT_TYPE", exchange.getRequestHeaders().getFirst("Content-Type"));
        putHeader(environment, "HTTP_CONTENT_ENCODING", exchange.getRequestHeaders().getFirst("Content-Encoding"));
        putHeader(environment, "GIT_PROTOCOL", exchange.getRequestHeaders().getFirst("Git-Protocol"));
        final Process process = builder.redirectError(ProcessBuilder.Redirect.DISCARD).start();
        try (var input = process.getOutputStream()) {
            input.write(body);
        }
        try (InputStream output = process.getInputStream()) {
            return output.readAllBytes();
        }
    }

    private static void putHeader(Map<String, String> environment, String name, String value) {
        if (value != null)
            environment.put(name, value);
    }

    private static void answer(HttpExchange exchange, byte[] response) throws IOException {
        int start = 0;
        int status = 200;
        while (true) {
            final ByteArrayOutputStream line = new ByteArrayOutputStream();
            while (response[start] != '\n')
                line.write(response[start++]);
            ++start;
            final String header = line.toString(StandardCharsets.UTF_8).trim();
            if (header.isEmpty())
                break;
            final String[] parts = header.split(": ", 2);
            if (parts[0].equals("Status"))
                status = Integer.parseInt(parts[1].substring(0, 3));
            else
                exchange.getResponseHeaders().add(parts[0], parts[1]);
        }
        exchange.sendResponseHeaders(status, response.length - start == 0 ? -1 : response.length - start);
        exchange.getResponseBody().write(response, start, response.length - start);
    }
}
