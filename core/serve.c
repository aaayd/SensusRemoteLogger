/* serve.c - the service's address for the screen: HTTP on 127.0.0.1, JSON answers, one request for each connection.
 * Any program on the unit can call it, so it never gives the token away. */
#include "app.h"

int query(const char *q, const char *key, char *out, u32 cap)
{
  u32 klen = st_len(key);
  out[0] = 0;
  while (q && *q) {
    if (st_starts(q, key) && q[klen] == '=') {
      u32 n = 0;
      for (q += klen + 1; *q && *q != '&' && n + 1 < cap; q++) {
        if (*q == '%' && st_hexval(q[1]) >= 0 && st_hexval(q[2]) >= 0) { out[n++] = (char)(st_hexval(q[1]) * 16 + st_hexval(q[2])); q += 2; }
        else out[n++] = *q == '+' ? ' ' : *q;
      }
      out[n] = 0;
      return 1;
    }
    while (*q && *q != '&') q++;
    if (*q) q++;
  }
  return 0;
}

int token_sound(char *t)
{
  u32 from = 0, n = 0;
  while (t[from] == ' ' || t[from] == '\t' || t[from] == '\r' || t[from] == '\n') from++;
  for (; t[from]; from++) t[n++] = st_lower(t[from]);
  while (n && (t[n - 1] == ' ' || t[n - 1] == '\t' || t[n - 1] == '\r' || t[n - 1] == '\n')) n--;
  t[n] = 0;
  if (n != 16) return 0;
  while (n) { n--; if (t[n] < 'a' || t[n] > 'z') return 0; }
  return 1;
}

static void result(st_buf *b, const char *error)
{
  if (!error) { sb_str(b, "{\"ok\":true}"); return; }
  sb_str(b, "{\"ok\":false,\"error\":"); sb_json(b, error); sb_str(b, "}");
}

static void handle(int s)
{
  static char req[4096];
  char head[200], *path, *q, *end;
  u32 n = 0;
  st_buf out;
  int is_post, status = 200, known = 1;
  for (;;) {                                           /* up to the end of the headers; nothing here has a body */
    int r = pl_recv(s, req + n, (u32)(sizeof req - 1 - n), 5000);
    if (r <= 0) return;
    n += (u32)r;
    req[n] = 0;
    if (st_find(req, "\r\n\r\n")) break;
    if (n >= sizeof req - 1) return;
  }
  is_post = st_starts(req, "POST ");
  if (!is_post && !st_starts(req, "GET ")) return;
  path = req + (is_post ? 5 : 4);
  for (end = path; *end && *end != ' ' && *end != '\r' && *end != '\n'; end++) {}
  *end = 0;
  for (q = path; *q && *q != '?'; q++) {}
  if (*q) *q++ = 0;
  sb_init(&out);
  if (is_post) { const char *e = service_post(path, q, &known); result(&out, e); if (!known) status = 404; }
  else if (!service_get(path, q, &out)) { sb_free(&out); status = 404; result(&out, "There is nothing at that address."); }
  memset(req, 0, sizeof req);                          /* a token may have been in it */
  if (out.failed) { sb_free(&out); status = 500; result(&out, "Not enough memory."); }
  n = (u32)st_fmt(head, sizeof head, "HTTP/1.1 %d %s\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: %u\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", status, status == 200 ? "OK" : "Error", out.len);
  if (pl_send(s, head, n) == 0 && out.len) pl_send(s, out.p, out.len);
  sb_free(&out);
}

int serve(u16 port)
{
  int ls = pl_listen_loopback(port);
  if (ls < 0) { pl_log("cannot listen on 127.0.0.1:%u", (u32)port); return -1; }
  for (;;) {
    int s = pl_accept(ls, 1000);
    if (s == -2) continue;
    if (s < 0) { pl_sleep(200); continue; }
    handle(s);
    pl_closesock(s);
  }
}
