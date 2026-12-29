package se.aetherchat;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;

/** The HTTP protocol served by AetherChat.lap. */
final class Chat {
    static final class Refused extends IOException { final int code; Refused(int c) { super("HTTP " + c); code = c; } }

    static boolean local(String ip) {
        return ip.matches("(10\\.\\d{1,3}|192\\.168|172\\.(1[6-9]|2\\d|3[01]))(\\.\\d{1,3}){2}");
    }

    private static String call(String url, String pin, String body) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection(Proxy.NO_PROXY);
        try {
            c.setConnectTimeout(3000);
            c.setReadTimeout(5000);
            c.setRequestProperty("X-Pin", pin);
            if (body != null) {
                byte[] b = body.getBytes(StandardCharsets.UTF_8);
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(b.length);
                try (OutputStream o = c.getOutputStream()) { o.write(b); }
            }
            if (c.getResponseCode() != 200) throw new Refused(c.getResponseCode());
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            try (InputStream in = c.getInputStream()) {
                byte[] buf = new byte[2048];
                for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            }
            return out.toString("UTF-8");
        } finally { c.disconnect(); }
    }

    /** Lines of seq, fromPhone, time, seen, text (tab separated). */
    static String fetch(String base, String pin, long ack) throws IOException { return call(base + "/m?a=" + ack, pin, null); }
    static void send(String base, String pin, long id, String text) throws IOException { call(base + "/s", pin, id + "\n" + text); }
}
