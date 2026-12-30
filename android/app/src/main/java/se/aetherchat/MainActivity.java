package se.aetherchat;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.*;
import android.provider.Settings;
import android.view.View;
import android.widget.*;
import java.util.*;
import java.util.concurrent.*;

public class MainActivity extends Activity {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final LinkedHashMap<String, String> history = new LinkedHashMap<>();
    private ScheduledExecutorService net;
    private SharedPreferences prefs;
    private EditText host, pin, input;
    private TextView status, log;
    private RadioButton usb;
    private volatile String base, code, pending;
    private volatile long pendingId, ack;

    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences("chat", MODE_PRIVATE);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setFitsSystemWindows(true);
        RadioGroup mode = new RadioGroup(this);
        mode.setOrientation(LinearLayout.HORIZONTAL);
        usb = new RadioButton(this); usb.setText("USB-C"); usb.setId(View.generateViewId());
        RadioButton eth = new RadioButton(this); eth.setText("Ethernet"); eth.setId(View.generateViewId());
        mode.addView(usb); mode.addView(eth); root.addView(mode);
        host = field(root, "P4 address (leave empty to search)");
        pin = field(root, "PIN shown on the P4");
        pin.setInputType(2);
        button(root, "Connect", v -> connect());
        button(root, "Phone network settings (USB tethering)", v -> startActivity(new Intent(Settings.ACTION_WIRELESS_SETTINGS)));
        status = new TextView(this); status.setText("Not connected"); root.addView(status);
        ScrollView scroll = new ScrollView(this);
        log = new TextView(this); log.setTextSize(17); scroll.addView(log);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        input = field(root, "Message");
        input.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(66)});
        button(root, "Send", v -> queue());
        setContentView(root);
        mode.setOnCheckedChangeListener((g, id) -> { base = null; host.setText(prefs.getString(key(), "")); host.setVisibility(usb.isChecked() ? View.GONE : View.VISIBLE); status.setText("Press Connect"); });
        mode.check(prefs.getBoolean("usb", false) ? usb.getId() : eth.getId());
        for (String line : prefs.getString("history", "").split("\n")) keep(line);
        pending = prefs.getString("pending", null);
        pendingId = prefs.getLong("pendingId", 0);
        show();
    }
    private String key() { return usb.isChecked() ? "usbHost" : "ethHost"; }
    private EditText field(LinearLayout r, String hint) {
        EditText e = new EditText(this); e.setHint(hint); e.setSingleLine(); r.addView(e); return e;
    }
    private void button(LinearLayout r, String text, View.OnClickListener l) {
        Button x = new Button(this); x.setText(text); x.setOnClickListener(l); r.addView(x);
    }
    /* DISCOVER-START */
    static String discover(String names) throws Exception {
        for (java.net.NetworkInterface n : java.util.Collections.list(java.net.NetworkInterface.getNetworkInterfaces())) {
            if (!n.isUp() || !n.getName().matches(names)) continue;
            for (java.net.InetAddress a : java.util.Collections.list(n.getInetAddresses())) {
                if (!(a instanceof java.net.Inet4Address)) continue;
                String own = a.getHostAddress(), net = own.substring(0, own.lastIndexOf('.') + 1);
                String found = scan(net, own, 8080);
                if (found != null) return found;
            }
        }
        return null;
    }
    static String scan(String net, String own, int port) throws Exception {
        java.util.concurrent.ExecutorService pool = java.util.concurrent.Executors.newFixedThreadPool(32);
        java.util.concurrent.CompletionService<String> done = new java.util.concurrent.ExecutorCompletionService<>(pool);
        for (int i = 1; i < 255; i++) {
            String ip = net + i;
            done.submit(() -> !ip.equals(own) && isBoard(ip, port) ? ip : null);
        }
        try {
            for (int i = 1; i < 255; i++) {
                String ip = done.take().get();
                if (ip != null) return ip;
            }
            return null;
        } finally { pool.shutdownNow(); }
    }
    static boolean isBoard(String ip, int port) {
        try {
            java.net.HttpURLConnection c = (java.net.HttpURLConnection) new java.net.URL("http://" + ip + ":" + port + "/").openConnection(java.net.Proxy.NO_PROXY);
            c.setConnectTimeout(700);
            c.setReadTimeout(2000);
            try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(c.getInputStream(), "UTF-8"))) {
                String line = r.readLine();
                return line != null && line.contains("<title>AetherChat");
            } finally { c.disconnect(); }
        } catch (Exception e) { return false; }
    }
    /* DISCOVER-END */
    private void search(String p) {
        boolean u = usb.isChecked();
        status.setText("Searching for the P4...");
        new Thread(() -> {
            String found = null;
            try { found = discover(u ? "(rndis|usb|ncm).*" : "(wlan|eth).*"); } catch (Exception e) { }
            String ip = found;
            ui.post(() -> {
                if (u != usb.isChecked()) return;
                if (ip == null) { status.setText(u ? "P4 not found. Is USB tethering on and the P4 app open?" : "P4 not found. Type the address shown on the P4"); return; }
                host.setText(ip);
                code = p; ack = 0; base = "http://" + ip + ":8080";
                status.setText("Found " + ip + ", connecting...");
            });
        }).start();
    }
    private void connect() {
        String h = host.getText().toString().trim(), p = pin.getText().toString().trim();
        if (p.length() != 6) { status.setText("Enter the 6-digit PIN shown on the P4"); return; }
        if (usb.isChecked() || h.isEmpty()) { base = null; search(p); return; }
        if (!Chat.local(h)) { status.setText("That is not a local IP address"); return; }
        prefs.edit().putString(key(), h).putBoolean("usb", usb.isChecked()).apply();
        code = p; ack = 0; base = "http://" + h + ":8080";
        status.setText("Connecting...");
    }
    private void queue() {
        String t = input.getText().toString().replace('\n', ' ').trim();
        if (t.isEmpty()) return;
        if (pending != null) { status.setText("Previous message is still waiting"); return; }
        pendingId = 1 + (new Random().nextInt() & 0x7fffffffL);
        pending = t; input.setText(""); save(); show();
    }
    private void keep(String line) {
        String[] f = line.split("\t", 5);
        if (f.length == 5) history.put(f[0] + f[1] + f[2] + f[4], line);
    }
    private void show() {
        StringBuilder s = new StringBuilder();
        for (String line : history.values()) {
            String[] f = line.split("\t", 5);
            s.append(f[2]).append(f[1].equals("1") ? " Me: " : " P4: ").append(f[4]).append(f[1].equals("1") ? "  (on P4)" : "").append('\n');
        }
        if (pending != null) s.append("Waiting to send: ").append(pending);
        log.setText(s);
    }
    private void save() {
        Iterator<String> it = history.keySet().iterator();
        while (history.size() > 500 && it.hasNext()) { it.next(); it.remove(); }
        prefs.edit().putString("history", String.join("\n", history.values())).putString("pending", pending).putLong("pendingId", pendingId).apply();
    }
    private void poll() {
        String b = base, p = code, t = pending;
        if (b == null) return;
        try {
            if (t != null) { Chat.send(b, p, pendingId, t); pending = null; }
            String text = Chat.fetch(b, p, ack);
            ui.post(() -> {
                if (!b.equals(base)) return;
                for (String line : text.split("\n")) {
                    keep(line);
                    if (line.indexOf('\t') > 0) ack = Long.parseLong(line.substring(0, line.indexOf('\t')));
                }
                status.setText("Connected"); save(); show();
            });
        } catch (Chat.Refused e) {
            if (e.code == 403) base = null; // stop, or the board changes its PIN
            if (e.code == 400 && t != null) pending = null;
            ui.post(() -> status.setText(e.code == 403 ? "Wrong PIN. Check the P4 and press Connect" : "P4 refused the message (" + e.code + ")"));
        } catch (Exception e) {
            ui.post(() -> status.setText("Disconnected, retrying: " + e.getMessage()));
        }
    }
    @Override protected void onResume() {
        super.onResume();
        net = Executors.newSingleThreadScheduledExecutor();
        net.scheduleWithFixedDelay(this::poll, 0, 1, TimeUnit.SECONDS);
    }
    @Override protected void onPause() { net.shutdown(); super.onPause(); }
}
