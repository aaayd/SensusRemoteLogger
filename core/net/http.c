/* http.c - HTTPS to one server, on BearSSL (from Homebrew's http.c, made for requests with a body), or plain HTTP to one at home. */
#include "util/util.h"
#include "platform/platform.h"
#include "net/net.h"
#include "net/roots.h"
#include "app.h"

#define CONNECT_TIMEOUT 20000u
#define LINE_CAP 2048u
#define BODY_MOST 65536u                              /* a longer answer is not read to its end: the connection is closed */

static struct { char origin[200], host[128], path[200]; u16 port; int plain; } g_srv;
static char g_token[80];
static int (*g_stopped)(void);
static u32 g_patience = 60000u, g_t0;

static struct {
  int sock;
  br_ssl_client_context *sc;
  br_x509_minimal_context *xc;
  u8 *iobuf;
  br_sslio_context io;
  u8 in[4096];
  u32 pos, len;
} g_c = { .sock = -1 };

void http_stop_when(int (*stopped)(void)) { g_stopped = stopped; pl_net_stop(stopped); }
int http_stopped(void) { return g_stopped && g_stopped(); }
void http_patience(u32 ms) { g_patience = ms; }
void http_token(const char *t) { st_copy(g_token, sizeof g_token, t); }
const char *http_origin(void) { return g_srv.origin; }
const char *http_base_path(void) { return g_srv.path; }
const char *http_host(void) { return g_srv.host; }
u16 http_port(void) { return g_srv.port; }
int http_plain(void) { return g_srv.plain; }

/* A certificate is judged by the clock, and the unit's may be wrong. This only catches what cannot be: before this program
 * was made, or after the last of the roots it knows has ended. */
int clock_wrong(void)
{
  u32 now = pl_unix();
  return now < 1798156800u /* 25 December 2026 */ || now > 2230000000u /* 2040 */;
}

int http_server(const char *u)
{
  u32 i = 0, port = 0;
  int plain = st_istarts(u, "http://");
  const char *p = u + (plain ? 7 : 8);
  memset(&g_srv, 0, sizeof g_srv);                    /* "": no server */
  if (!plain && !st_istarts(u, "https://")) return 0;
  while (*p && *p != '/' && *p != ':') {
    if (i + 1 >= sizeof g_srv.host || (u8)*p <= ' ' || *p == '@' || *p == '?' || *p == '#') return 0;
    g_srv.host[i++] = *p++;
  }
  g_srv.host[i] = 0;
  g_srv.port = plain ? 80 : 443;
  if (!i || (plain && !home_ip(g_srv.host))) return 0;
  if (*p == ':') {
    for (p++; st_isdigit(*p); p++) { port = port * 10 + (u32)(*p - '0'); if (port > 65535) return 0; }
    if (!port) return 0;
    g_srv.port = (u16)port;
  }
  if (*p != '/' || (u32)(p - u) >= sizeof g_srv.origin || st_len(p) >= sizeof g_srv.path) return 0;
  for (i = 0; i < (u32)(p - u); i++) g_srv.origin[i] = i < 8 ? st_lower(u[i]) : u[i];
  g_srv.origin[i] = 0;
  st_copy(g_srv.path, sizeof g_srv.path, p);
  g_srv.plain = plain;
  return 1;
}

/* "192.168.1.20", with or without http://, a port and a path -> "http://192.168.1.20:8080/files/" (8080: tusd's own port).
 * 1: done, 0: it is no address of a home network */
static int home_text(char *out, u32 cap, const char *in)
{
  char host[20];
  u32 n = 0, i;
  if (st_istarts(in, "https://")) return 0;
  if (st_istarts(in, "http://")) in += 7;
  while (in[n] && in[n] != ':' && in[n] != '/' && in[n] != ' ') n++;
  if (!n || n >= sizeof host || st_len(in) + 24u >= cap) return 0;
  st_copy(host, n + 1, in);
  if (!home_ip(host)) return 0;
  st_copy(out, cap, "http://"); st_cat(out, cap, host);
  if (in[n] == ':') {
    u32 port = 0;
    for (i = n + 1; st_isdigit(in[i]) && i < n + 7; i++) port = port * 10 + (u32)(in[i] - '0');
    if (!port || port > 65535) return 0;
    st_fmt(out + st_len(out), cap - st_len(out), ":%u", port);
    n = i;
  } else st_cat(out, cap, ":8080");
  for (i = st_len(in); i > n && in[i - 1] == ' '; ) i--;
  if (i > n && in[n] != '/') return 0;
  if (i <= n + 1) { st_cat(out, cap, "/files/"); return 1; }
  for (; n < i; n++) {
    u32 l = st_len(out);
    if ((u8)in[n] <= ' ' || (u8)in[n] >= 127) return 0;
    out[l] = in[n]; out[l + 1] = 0;
  }
  if (out[st_len(out) - 1] != '/') st_cat(out, cap, "/");
  return 1;
}

/* What somebody typed, made into the whole address: "logs.example.com" becomes "https://logs.example.com/files/". 0, or what is wrong */
const char *http_server_text(char *out, u32 cap, const char *in)
{
  u32 n, i, dots = 0;
  while (*in == ' ') in++;
  if (home_text(out, cap, in)) return 0;
  if (st_istarts(in, "http://")) return "Without https:// only an address at home works, such as 192.168.1.20. Elsewhere the logs could be read on the way.";
  st_copy(out, cap, st_istarts(in, "https://") ? "" : "https://");
  if (st_len(out) + st_len(in) + 8u >= cap) return "The address is too long.";
  st_cat(out, cap, in);
  for (n = st_len(out); n && out[n - 1] == ' '; ) out[--n] = 0;
  for (i = 8; out[i] && out[i] != '/'; i++) {
    out[i] = st_lower(out[i]);
    if (out[i] == '.') dots++;
#ifdef ST_IHU
    if (out[i] == ':') return "The address cannot have a port: the car only lets 443 out.";
#endif
  }
  for (n = 0; out[n]; n++) if ((u8)out[n] <= ' ' || (u8)out[n] >= 127) return "That is not an address.";
  if (!out[i]) st_cat(out, cap, "/files/");
  else if (out[n - 1] != '/') st_cat(out, cap, "/");
  if (i < 11 || (!dots && !st_istarts(out, "https://localhost")) || out[8] == '.' || out[i - 1] == '.') return "That is not an address. It looks like logs.example.com";
  return 0;
}

/* The address that came with the package: only in one that its owner built for the own car (build.py --mine). 0: there is one */
int http_server_shipped(char *out, u32 cap)
{
  char path[340], *t;
  int bad;
  st_fmt(path, sizeof path, "%s\\server.txt", g_app);
  t = pl_read_all(path, 0, 400);
  bad = !t || http_server_text(out, cap, t) != 0;
  pl_free(t);
  if (bad) out[0] = 0;
  return bad ? -1 : 0;
}

/* ---- the connection ------------------------------------------------------------- */

static int late(void) { return (int)(pl_ticks() - g_t0) >= (int)g_patience || http_stopped(); }

static int low_read(void *ctx, unsigned char *buf, size_t len)
{
  int r;
  (void)ctx;
  do r = pl_recv(g_c.sock, buf, (u32)len, 250);
  while (r == -2 && !late());
  return r > 0 ? r : -1;
}

static int low_write(void *ctx, const unsigned char *buf, size_t len)
{
  int r;
  (void)ctx;
  do r = pl_send_some(g_c.sock, buf, (u32)len, 250);
  while (r == -2 && !late());
  return r > 0 ? r : -1;
}

void http_close(void)
{
  if (g_c.sock >= 0) pl_closesock(g_c.sock);
  g_c.sock = -1;
  g_c.pos = g_c.len = 0;
  pl_free(g_c.sc); pl_free(g_c.xc); pl_free(g_c.iobuf);
  g_c.sc = 0; g_c.xc = 0; g_c.iobuf = 0;
}

static int fail(http_res *res, int trouble, const char *why)
{
  res->status = 0;
  res->trouble = trouble;
  st_copy(res->why, sizeof res->why, why);
  http_close();
  return -1;
}

/* the connection ended, or could not be made safe: why */
static int broken(http_res *res, const char *when)
{
  int e = g_c.sc ? br_ssl_engine_last_error(&g_c.sc->eng) : 0, t = NET_TLS;
  char why[200];
  const char *text = "the secure connection failed";
  if (e == 0 || e == BR_ERR_IO) {
    t = late() ? NET_SILENT : NET_LOST;
    text = http_stopped() ? "stopped" : t == NET_SILENT ? "no answer in time" : "the connection was lost";
  } else if (e == BR_ERR_X509_EXPIRED) { t = NET_CLOCK; text = "the certificate is not valid at the time of the unit's clock"; }
  else if (e == BR_ERR_X509_NOT_TRUSTED) { t = NET_CERT; text = "the certificate is from an authority this app does not know"; }
  else if (e == BR_ERR_X509_BAD_SERVER_NAME) { t = NET_CERT; text = "the certificate is for another host"; }
  else if (e >= BR_ERR_X509_OK && e < BR_ERR_X509_OK + 64) { t = NET_CERT; text = "the certificate is not good"; }
  st_fmt(why, sizeof why, "%s: %s (TLS %d)", when, text, e);
  return fail(res, t, why);
}

int http_open(http_res *res)
{
  u8 seed[32];
  u32 days, secs, unix_now;
  int code = 0;
  char why[160] = "", permit[160] = "", host[140];
  if (g_c.sock >= 0) return 0;
  g_t0 = pl_ticks();
  memset(res, 0, sizeof *res);
  if (!g_srv.plain && !g_ntas) return fail(res, NET_CERT, "no trusted certificate roots are loaded (cacert.pem)");
  if (g_srv.plain) st_fmt(host, sizeof host, "%s:%u", g_srv.host, (u32)g_srv.port); else st_copy(host, sizeof host, g_srv.host);
  permit_acquire(host, permit, sizeof permit);        /* refused: try all the same, the firewall rule alone may do */
  g_t0 = pl_ticks();
  g_c.sock = pl_connect(g_srv.host, g_srv.port, CONNECT_TIMEOUT, &code, why, sizeof why);
  if (g_c.sock < 0) {
    if (permit[0]) { st_cat(why, sizeof why, "; "); st_cat(why, sizeof why, permit); }
    return fail(res, code == 10013 ? NET_BLOCKED : code == 11001 || code == 11002 || code == 11004 ? NET_NAME
                     : code == 10050 || code == 10051 || code == 10065 ? NET_ROUTE : NET_SILENT, why);
  }
  if (g_srv.plain) { res->trouble = NET_OK; return 0; }
  g_c.sc = pl_alloc(sizeof *g_c.sc);
  g_c.xc = pl_alloc(sizeof *g_c.xc);
  g_c.iobuf = pl_alloc(BR_SSL_BUFSIZE_BIDI);
  if (!g_c.sc || !g_c.xc || !g_c.iobuf) return fail(res, NET_MEMORY, "out of memory");
  br_ssl_client_init_full(g_c.sc, g_c.xc, g_tas, g_ntas);
  br_ssl_engine_set_versions(&g_c.sc->eng, BR_TLS12, BR_TLS12);
  unix_now = pl_unix();                               /* as pl_unix sees it, so that the tests' clock counts here as well */
  days = unix_now / 86400u + 719528u; secs = unix_now % 86400u;
  br_x509_minimal_set_time(g_c.xc, days, secs);
  br_ssl_engine_set_buffer(&g_c.sc->eng, g_c.iobuf, BR_SSL_BUFSIZE_BIDI, 1);
  pl_random(seed, sizeof seed);
  br_ssl_engine_inject_entropy(&g_c.sc->eng, seed, sizeof seed);
  if (!br_ssl_client_reset(g_c.sc, g_srv.host, 0)) return broken(res, "TLS could not start");      /* the name is sent (SNI) and checked */
  br_sslio_init(&g_c.io, &g_c.sc->eng, low_read, 0, low_write, 0);
  if (br_sslio_flush(&g_c.io) < 0) return broken(res, "handshake");       /* runs the handshake to its end */
  if (!(br_ssl_engine_current_state(&g_c.sc->eng) & BR_SSL_SENDAPP)) return broken(res, "handshake");
  res->trouble = NET_OK;
  return 0;
}

void http_tls_text(char *out, u32 cap)
{
  br_ssl_session_parameters p;
  if (!g_c.sc) { st_copy(out, cap, g_srv.plain ? "not encrypted" : "not connected"); return; }
  br_ssl_engine_get_session_parameters(&g_c.sc->eng, &p);
  st_fmt(out, cap, "%s, %s (0x%04x)", p.version == BR_TLS12 ? "TLS 1.2" : "older TLS",
         p.cipher_suite == BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256 ? "ECDHE-ECDSA-AES128-GCM-SHA256"
         : p.cipher_suite == BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384 ? "ECDHE-ECDSA-AES256-GCM-SHA384"
         : p.cipher_suite == BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256 ? "ECDHE-ECDSA-CHACHA20-POLY1305" : "another cipher", (u32)p.cipher_suite);
}

/* ---- the answer ------------------------------------------------------------------ */

static int put(const void *p, u32 n)
{
  const u8 *b = p;
  if (!g_srv.plain) return br_sslio_write_all(&g_c.io, p, n) < 0;
  while (n) {
    int r = low_write(0, b, n);
    if (r <= 0) return 1;
    b += r; n -= (u32)r;
  }
  return 0;
}

static int rd_byte(void)
{
  if (g_c.pos >= g_c.len) {
    int n = g_srv.plain ? low_read(0, g_c.in, sizeof g_c.in) : br_sslio_read(&g_c.io, g_c.in, sizeof g_c.in);
    if (n <= 0) return -1;
    g_c.pos = 0; g_c.len = (u32)n;
  }
  return g_c.in[g_c.pos++];
}

/* one line without its end; of one that does not fit the start is kept. -1: the connection ended */
static int rd_line(char *out, u32 cap)
{
  u32 n = 0;
  for (;;) {
    int ch = rd_byte();
    if (ch < 0 || n > 65536u) return -1;
    if (ch == '\n') break;
    if (ch == '\r') continue;
    if (n + 1 < cap) out[n] = (char)ch;
    n++;
  }
  out[n < cap ? n : cap - 1] = 0;
  return (int)n;
}

static void answer(int no_body, http_res *res)
{
  static char line[LINE_CAP];
  u32 length = 0, status, left;
  int have = 0, chunked, closing, n;
  do {                                                /* a 1xx answer is followed by the real one */
    chunked = 0;
    n = rd_line(line, sizeof line);
    if (n < 0) { broken(res, "waiting for the answer"); return; }
    if (n < 12 || !st_starts(line, "HTTP/1.") || !st_isdigit(line[9]) || !st_isdigit(line[10]) || !st_isdigit(line[11])) { fail(res, NET_ANSWER, "the server did not answer with HTTP"); return; }
    closing = line[7] == '0';
    status = (u32)(line[9] - '0') * 100u + (u32)(line[10] - '0') * 10u + (u32)(line[11] - '0');
    for (;;) {
      char *v = line;
      n = rd_line(line, sizeof line);
      if (n < 0) { broken(res, "reading the answer"); return; }
      if (n == 0) break;
      while (*v && *v != ':') v++;
      if (!*v) continue;
      *v++ = 0;
      while (*v == ' ' || *v == '\t') v++;
      for (n = (int)st_len(v); n && (v[n - 1] == ' ' || v[n - 1] == '\t'); ) v[--n] = 0;
      if (st_ieq(line, "Content-Length")) have = st_parse_u32(v, &length);
      else if (st_ieq(line, "Transfer-Encoding")) chunked = 1;
      else if (st_ieq(line, "Connection")) { if (st_ieq(v, "close")) closing = 1; }
      else if (st_ieq(line, "Upload-Offset")) res->has_offset = st_parse_u32(v, &res->offset);
      else if (st_ieq(line, "Upload-Length")) res->has_length = st_parse_u32(v, &res->length);
      else if (st_ieq(line, "Upload-Defer-Length")) res->deferred = st_eq(v, "1");
      else if (st_ieq(line, "Retry-After")) { if (!st_parse_u32(v, &res->retry_after)) res->retry_after = 0; }
      else if (st_ieq(line, "Location")) { if (st_len(v) < sizeof res->location) st_copy(res->location, sizeof res->location, v); }
    }
  } while (status >= 100 && status < 200);
  res->status = status;
  if (!no_body && status != 204 && status != 304) {   /* nothing in the text matters; it is read so that the connection can go on */
    if (chunked || !have || length > BODY_MOST) closing = 1;
    else for (left = length; left; left--) if (rd_byte() < 0) { closing = 1; break; }
  }
  if (closing) http_close();
}

void http_request(const char *method, const char *path, const char *headers, const void *body, u32 n, http_res *res)
{
  st_buf b;
  int bad;
  if (http_open(res)) return;
  memset(res, 0, sizeof *res);
  g_t0 = pl_ticks();
  sb_init(&b);
  sb_str(&b, method); sb_str(&b, " "); sb_str(&b, path);
  sb_str(&b, " HTTP/1.1\r\nHost: "); sb_str(&b, g_srv.host);
  if (g_srv.port != (g_srv.plain ? 80 : 443)) sb_fmt(&b, ":%u", (u32)g_srv.port);
  sb_str(&b, "\r\nUser-Agent: VolvoLogger/1.0\r\nTus-Resumable: 1.0.0\r\n");
  if (g_token[0]) { sb_str(&b, "Authorization: Bearer "); sb_str(&b, g_token); sb_str(&b, "\r\n"); }
  if (headers) sb_str(&b, headers);
  if (body || !(st_eq(method, "HEAD") || st_eq(method, "OPTIONS"))) sb_fmt(&b, "Content-Length: %u\r\n", n);
  sb_str(&b, "\r\n");
  if (b.failed) { sb_free(&b); fail(res, NET_MEMORY, "out of memory"); return; }
  bad = put(b.p, b.len) || (n && put(body, n)) || (!g_srv.plain && br_sslio_flush(&g_c.io) < 0);
  memset(b.p, 0, b.len);
  sb_free(&b);
  if (bad) { broken(res, "sending"); return; }
  answer(st_eq(method, "HEAD"), res);
}
