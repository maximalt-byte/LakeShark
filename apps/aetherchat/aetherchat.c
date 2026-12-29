/* AetherChat for LakeShark (app API 2.17). */
#define LAP_TARGET_API_217
#include "lakeshark_app.h"
#include <stdlib.h>
#include <string.h>

#define NMSG 30
#define TMAX 200
#define NCLI 4
#define MAGIC 0x41434831u
typedef struct { uint32_t seq, cid; uint8_t phone, seen; char at[6]; char text[TMAX + 1]; } msg_t;
static struct { uint32_t magic, next; int n; msg_t m[NMSG]; } h;
typedef struct { int fd, in, len, off; uint32_t t0; char rq[1025], out[8192]; } cli_t;
static cli_t c[NCLI];
static int lfd = -1, dlg = -1, bad, scroll, dirty;
static char pin[7], typed[TMAX + 1], note[48];

static const char PAGE[] =
"<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>AetherChat</title><style>body{font:16px sans-serif;margin:12px}#l div{margin:6px 0;white-space:pre-wrap}"
"input,button{font:inherit;padding:8px}#t{width:65%}</style><h3>AetherChat &middot; T-Display P4</h3>"
"<input id=p inputmode=numeric placeholder=PIN><p id=s>Enter the PIN</p><div id=l></div>"
"<input id=t maxlength=100 placeholder=Message><button id=b>Send</button><script>"
"let a=0,q=null;const H=()=>({'X-Pin':p.value});"
"async function poll(){try{if(p.value.length==6){let r=await fetch('/m?a='+a,{headers:H()});"
"if(!r.ok)throw r.status==403?'Wrong PIN':'Error '+r.status;let x=await r.text();l.textContent='';"
"for(let n of x.split('\\n').filter(Boolean)){let f=n.split('\\t'),d=document.createElement('div');a=+f[0];"
"d.textContent=f[2]+' '+(f[1]=='1'?'Phone':'P4')+': '+f[4]+(f[1]=='1'?' (received by P4)':'');l.append(d)}"
"s.textContent='Connected'}}catch(e){s.textContent=String(e)}setTimeout(poll,1000)}"
"b.onclick=async()=>{if(!t.value.trim())return;if(!q||q.v!=t.value)q={v:t.value,i:1+Math.random()*4e9>>>0};"
"try{let r=await fetch('/s',{method:'POST',headers:H(),body:q.i+'\\n'+q.v});"
"if(!r.ok)throw r.status;t.value='';q=null}catch(e){s.textContent='NOT sent ('+e+'). Press Send to retry'}};"
"poll()</script>";

static void new_pin(void) { snprintf(pin, sizeof pin, "%06u", (unsigned)(lap_random() % 1000000u)); bad = 0; }
static void save(void) { dirty = lap_save("history", &h, sizeof h) < 0; }

static bool add(int phone, uint32_t cid, const char *s) {
    size_t len = strlen(s);
    if (!len || len > TMAX) return false;
    for (int i = 0; cid && i < h.n; i++) if (h.m[i].cid == cid) return true; /* retry of a stored message */
    if (h.n == NMSG) { memmove(h.m, h.m + 1, sizeof(msg_t) * (NMSG - 1)); h.n--; }
    msg_t *m = &h.m[h.n++];
    lap_time_t now; lap_time(&now);
    m->seq = h.next++; m->cid = cid; m->phone = phone; m->seen = 0;
    snprintf(m->at, sizeof m->at, "%02d:%02d", now.hour % 24, now.minute % 60);
    for (size_t i = 0; i <= len; i++) m->text[i] = (s[i] && (unsigned char)s[i] < 32) ? ' ' : s[i];
    scroll = 0; save();
    return true;
}

static const char *hdr(const char *rq, const char *name) {
    for (const char *p = strstr(rq, "\r\n"); p && p[2] != '\r'; p = strstr(p + 2, "\r\n")) {
        const char *a = p + 2, *b = name;
        while (*b && (*a | 32) == (*b | 32)) a++, b++;
        if (!*b && *a == ':') { a++; while (*a == ' ') a++; return a; }
    }
    return NULL;
}

static void reply(cli_t *k, const char *status, const char *type, const char *body) {
    k->len = snprintf(k->out, sizeof k->out, "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\n"
        "Content-Length: %u\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n%s",
        status, type, (unsigned)strlen(body), body);
    k->off = 0;
}

/* Fills k->out once the whole request has arrived. */
static void handle(cli_t *k) {
    static char list[7600];
    char *body = strstr(k->rq, "\r\n\r\n");
    if (!body) return;
    body += 4;
    const char *cl = hdr(k->rq, "content-length");
    unsigned long want = cl ? strtoul(cl, NULL, 10) : 0;
    if (want > 1024u - (unsigned)(body - k->rq)) { reply(k, "413 Too Large", "text/plain", "too large"); return; }
    if (strlen(body) < want) return;
    if (!strncmp(k->rq, "GET / ", 6)) { reply(k, "200 OK", "text/html", PAGE); return; }
    const char *p = hdr(k->rq, "x-pin");
    if (!p || strncmp(p, pin, 6) || p[6] != '\r') {
        if (p && ++bad >= 10) new_pin(); /* guessing: change it */
        reply(k, "403 Forbidden", "text/plain", "pin"); return;
    }
    bad = 0;
    if (!strncmp(k->rq, "GET /m?a=", 9)) {
        uint32_t ack = strtoul(k->rq + 9, NULL, 10);
        size_t u = 0; list[0] = 0;
        for (int i = 0; i < h.n; i++) {
            msg_t *m = &h.m[i];
            if (!m->phone && !m->seen && m->seq <= ack) m->seen = 1, save();
            u += snprintf(list + u, sizeof list - u, "%u\t%d\t%s\t%d\t%s\n", (unsigned)m->seq, m->phone, m->at, m->seen, m->text);
        }
        reply(k, "200 OK", "text/plain", list);
    } else if (!strncmp(k->rq, "POST /s ", 8)) {
        char *t = strchr(body, '\n');
        if (t && add(1, strtoul(body, NULL, 10), t + 1)) reply(k, "200 OK", "text/plain", "ok");
        else reply(k, "400 Bad Request", "text/plain", "bad or too long");
    } else reply(k, "404 Not Found", "text/plain", "no");
}

static void drop(cli_t *k) { lap_tcp_close(k->fd); k->fd = -1; }

static void serve(void) {
    if (lfd < 0 || lap_tcp_state(lfd) != LAP_TCP_LISTENING) return;
    for (int i = 0; i < NCLI; i++) {
        cli_t *k = &c[i];
        if (k->fd < 0) {
            char ip[16];
            int fd = lap_tcp_accept(lfd, ip, sizeof ip);
            if (fd >= 0) k->fd = fd, k->in = k->len = k->off = 0, k->t0 = lap_millis();
            continue;
        }
        if (lap_millis() - k->t0 > 8000) { drop(k); continue; }
        if (!k->len) {
            int r = lap_tcp_recv(k->fd, k->rq + k->in, 1024 - k->in);
            if (r > 0) { k->in += r; k->rq[k->in] = 0; handle(k); if (!k->len && k->in >= 1024) drop(k); }
            else if (r != LAP_NET_EAGAIN) drop(k);
        } else {
            int r = lap_tcp_send(k->fd, k->out + k->off, k->len - k->off);
            if (r > 0) k->off += r; else if (r != LAP_NET_EAGAIN) { drop(k); continue; }
            if (k->off == k->len) lap_tcp_finish(k->fd), k->fd = -1;
        }
    }
}

static void write_msg(void) { if (dlg < 0) dlg = lap_text_input("Message", typed, TMAX, 0); }

static void enter(void) {
    memset(&h, 0, sizeof h);
    if (lap_load("history", &h, sizeof h) < 0 || h.magic != MAGIC || h.n < 0 || h.n > NMSG)
        memset(&h, 0, sizeof h), h.magic = MAGIC, h.next = 1;
    for (int i = 0; i < NCLI; i++) c[i].fd = -1;
    dlg = -1; scroll = 0; typed[0] = note[0] = 0; new_pin();
    lfd = -1;
    snprintf(note, sizeof note, "TAP HERE TO START SERVER");
    lap_keep_awake(true);
}

static void leave(void) {
    for (int i = 0; i < NCLI; i++) if (c[i].fd >= 0) drop(&c[i]);
    if (lfd >= 0) lap_tcp_close(lfd);
    lfd = -1;
}

static void draw(void) {
    int w = lap_cols(), rows = lap_rows(), y = rows - 4, v = 0, skip;
    uint8_t n = LAP_ATTR(LAP_WHITE, LAP_BLACK), g = LAP_ATTR(LAP_GREEN | LAP_BRIGHT, LAP_BLACK);
    char s[96];
    serve();
    if (dirty) save();
    if (dlg >= 0) {
        int val, r = lap_dialog_poll(dlg, typed, sizeof typed, &val);
        if (r) {
            if (r == 1 && add(0, 0, typed)) typed[0] = 0;
            if (r < 0) snprintf(note, sizeof note, "Keyboard error %d", r);
            dlg = -1;
        }
    }
    int sw = lap_swipe();
    if (sw == LAP_SWIPE_DOWN) scroll += 4;
    if (sw == LAP_SWIPE_UP) scroll = scroll > 4 ? scroll - 4 : 0;
    lap_clear(n);
    lap_net_info_t ni; memset(&ni, 0, sizeof ni);
    int e = lap_net_info(LAP_NETIF_ETH, &ni);
    if (ni.kind == LAP_NETIF_NONE) snprintf(s, sizeof s, "NO RJ45 SUPPORT IN FIRMWARE (%d)", e);
    else if (!ni.link_up) snprintf(s, sizeof s, "Cable down or no IP");
    else snprintf(s, sizeof s, "http://%s:8080", ni.ip);
    lap_put_str(0, 0, s, g);
    int st = lfd < 0 ? lfd : lap_tcp_state(lfd);
    snprintf(s, sizeof s, "PIN %s  server %s %d", pin, st == LAP_TCP_LISTENING ? "on" : "off", st);
    lap_put_str(0, 1, s, n);
    lap_put_str(0, 2, note, n);
    int width = w > 0 && w < 95 ? w : 95;
    skip = scroll;
    for (int i = h.n - 1; i >= 0 && y > 2; i--) {
        msg_t *m = &h.m[i];
        static char line[TMAX + 32];
        int len = snprintf(line, sizeof line, "%s %s%s %s", m->at, m->phone ? "Phone:" : "Me:", m->phone ? "" : m->seen ? "[ok]" : "[..]", m->text);
        for (v = (len - 1) / (width ? width : 1); v >= 0 && y > 2; v--) {
            if (skip) { skip--; continue; }
            snprintf(s, width + 1, "%s", line + v * width);
            lap_put_str(0, y--, s, m->phone ? g : n);
        }
    }
    lap_put_str(0, rows - 2, "[ WRITE MESSAGE ]", LAP_ATTR(LAP_BLACK, LAP_GREEN));
    lap_put_str(width - 11, rows - 2, "[ NEW PIN ]", n);
}

static bool touch(int col, int row) {
    if (row < 4 && lfd == -1) { note[0] = 0; lfd = lap_tcp_listen(8080); return true; }
    if (row < lap_rows() - 3) return false;
    if (col >= lap_cols() - 12) new_pin(); else write_msg();
    return true;
}
static bool key(lap_key_t k, char ch) { (void)ch; if (k != LAP_KEY_ENTER) return false; write_msg(); return true; }

LAP_APP(.id = "aetherchat", .name = "AETHERCHAT", .sub = "phone chat over LAN", .version = "0.1",
        .author = "maximalt-byte", .color = LAP_GREEN, .flags = LAP_CAP_NETWORK,
        .enter = enter, .leave = leave, .draw = draw, .touch = touch, .key = key);
