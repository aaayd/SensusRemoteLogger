/* store.c - what must survive a power cut: how far each log is uploaded, the token, the switches.
 *
 * The state is written to state.tmp and flushed, then state.json becomes state.bak and state.tmp becomes state.json. At any moment
 * one of the three is whole; each carries its own checksum. */
#include "track.h"
#include "net/net.h"
#include <bearssl.h>

#define STATE OWN "\\state.json"
#define STATE_TMP OWN "\\state.tmp"
#define STATE_BAK OWN "\\state.bak"
#define SETTINGS OWN "\\settings.json"
#define TOKEN OWN "\\token.txt"
#define SERVER OWN "\\server.txt"
#define MARK "RemoteLogger-state-1 "

app_t *g_apps;
log_t *g_logs;
app_t *g_last_app;
int g_dirty;

char *dup_text(const char *s)
{
  u32 n = st_len(s) + 1;
  char *p = pl_alloc(n);
  if (p) memcpy(p, s, n);
  return p;
}

app_t *app_get(const char *name)
{
  app_t **at, *a;
  for (at = &g_apps; *at; at = &(*at)->next) if (st_ieq((*at)->name, name)) return *at;       /* file names have no case on the unit */
  a = pl_alloc(sizeof *a);
  if (a) a->name = dup_text(name);
  if (!a || !a->name) { pl_free(a); return 0; }
  a->on = 1;
  a->usb = st_eq(name, USB);
  *at = a;
  return a;
}

void log_free(log_t *r)
{
  log_t **at;
  for (at = &g_logs; *at; at = &(*at)->next) if (*at == r) { *at = r->next; break; }
  pl_free(r->name); pl_free(r->url); pl_free(r);
}

static void checksum(const char *p, u32 n, char hex[65])
{
  br_sha256_context c;
  u8 h[32];
  br_sha256_init(&c);
  br_sha256_update(&c, p, n);
  br_sha256_out(&c, h);
  st_hex(hex, h, 32);
}

static void put_hex(st_buf *b, const char *key, u32 v) { sb_fmt(b, ",\"%s\":\"%x\"", key, v); }

static u32 get_hex(js_node *o, const char *key)
{
  char t[12] = "0x";
  u32 v = 0;
  st_cat(t, sizeof t, js_str(o, key, "0"));
  return st_parse_u32(t, &v) ? v : 0;
}

int state_save(void)
{
  st_buf b, f;
  app_t *a;
  log_t *r;
  char hex[65];
  int first = 1, rc = -1;
  sb_init(&b); sb_init(&f);
  sb_str(&b, "{\"apps\":[");
  for (a = g_apps; a; a = a->next) {
    if (!a->last_ok) continue;
    sb_str(&b, first ? "\n{\"name\":" : ",\n{\"name\":"); sb_json(&b, a->name); sb_fmt(&b, ",\"last\":%u}", a->last_ok);
    first = 0;
  }
  sb_str(&b, "],\n\"logs\":[");
  for (r = g_logs, first = 1; r; r = r->next, first = 0) {
    sb_str(&b, first ? "\n{\"app\":" : ",\n{\"app\":"); sb_json(&b, r->app->name);
    sb_str(&b, ",\"file\":"); sb_json(&b, r->name);
    put_hex(&b, "made_hi", r->made.hi); put_hex(&b, "made_lo", r->made.lo);
    sb_fmt(&b, ",\"head\":%u,\"hash\":\"%s\",\"url\":", r->hlen, r->hash); sb_json(&b, r->url ? r->url : "");
    sb_fmt(&b, ",\"base\":%u,\"sent\":%u,\"size\":%u,\"changed\":%u,\"finished\":%s,\"closing\":%s,\"foreign\":%s}", r->base, r->sent, r->size, r->changed,
           r->finished ? "true" : "false", r->closing ? "true" : "false", r->foreign ? "true" : "false");
  }
  sb_str(&b, "]}\n");
  if (!b.failed) {
    checksum(b.p, b.len, hex);
    sb_str(&f, MARK); sb_str(&f, hex); sb_str(&f, "\n"); sb_add(&f, b.p, b.len);
  }
  if (!b.failed && !f.failed && (pl_isdir(OWN) || pl_mkdirs(OWN) == 0) && pl_write_new(STATE_TMP, f.p, f.len) == 0) {
    if (pl_exists(STATE)) { pl_delete(STATE_BAK); pl_rename(STATE, STATE_BAK); }
    rc = pl_rename(STATE_TMP, STATE);
  }
  sb_free(&b); sb_free(&f);
  if (!rc) g_dirty = 0;
  return rc;
}

/* 1 and the logs are in the list; 0: it is not whole */
static int state_read(char *text, u32 n)
{
  char hex[65];
  u32 m = sizeof MARK - 1, i;
  js_arena a;
  js_node *root, *o;
  if (n < m + 65 || !st_starts(text, MARK) || text[m + 64] != '\n') return 0;
  checksum(text + m + 65, n - m - 65, hex);
  for (i = 0; i < 64; i++) if (text[m + i] != hex[i]) return 0;
  root = js_parse(text + m + 65, n - m - 65, &a);
  if (!root) return 0;
  o = js_get(root, "apps");
  for (o = o ? o->child : 0; o; o = o->next) { app_t *p = app_get(js_str(o, "name", "?")); if (p) p->last_ok = js_num(o, "last", 0); }
  o = js_get(root, "logs");
  for (o = o ? o->child : 0; o; o = o->next) {
    log_t *r = pl_alloc(sizeof *r);
    const char *url = js_str(o, "url", "");
    if (!r) break;
    r->app = app_get(js_str(o, "app", "?"));
    r->name = dup_text(js_str(o, "file", "?"));
    r->url = url[0] ? dup_text(url) : 0;
    if (!r->app || !r->name) { pl_free(r->name); pl_free(r->url); pl_free(r); break; }
    r->made.hi = get_hex(o, "made_hi"); r->made.lo = get_hex(o, "made_lo");
    r->hlen = js_num(o, "head", 0);
    st_copy(r->hash, sizeof r->hash, js_str(o, "hash", ""));
    r->base = js_num(o, "base", 0); r->sent = js_num(o, "sent", 0);
    r->size = js_num(o, "size", 0); r->changed = js_num(o, "changed", 0);
    r->finished = (u8)js_bool(o, "finished", 0); r->closing = (u8)js_bool(o, "closing", 0); r->foreign = (u8)js_bool(o, "foreign", 0);
    r->verify = 1; r->stale = 1;                      /* what the server has may be more than what was saved */
    r->next = g_logs; g_logs = r;
  }
  js_free(&a);
  return 1;
}

static void read_settings(void)
{
  u32 n = 0;
  int i;
  for (i = 0; i < 2; i++) {
    char *t = pl_read_all(i ? SETTINGS ".tmp" : SETTINGS, &n, 65536);
    js_arena a;
    js_node *root = t ? js_parse(t, n, &a) : 0, *o = root ? js_get(root, "off") : 0;
    if (root) {
      for (o = o ? o->child : 0; o; o = o->next) { app_t *p = o->type == JS_STR ? app_get(o->str) : 0; if (p) p->on = 0; }
      js_free(&a);
    }
    pl_free(t);
    if (root) return;
  }
}

int state_load(void)
{
  static const char *const FILES[3] = { STATE, STATE_TMP, STATE_BAK };
  static int tries;
  int i, broken = 0;
  for (i = 0; i < 3; i++) {
    u32 n = 0;
    char *t;
    int ok;
    if (!pl_exists(FILES[i])) continue;
    t = pl_read_all(FILES[i], &n, 8u * 1024u * 1024u);
    if (!t && tries++ < 10) return -1;                /* it is there and cannot be read: perhaps the drive is not ready. Do not begin anew */
    ok = t && state_read(t, n);
    pl_free(t);
    if (ok) { if (i || broken) pl_log("the state was taken from %s", FILES[i]); break; }
    broken++;
    pl_log("%s is damaged", FILES[i]);
  }
  if (i == 3 && broken) pl_log("no whole state is left: all logs are uploaded again");
  read_settings();
  return 0;
}

int settings_save(void)
{
  st_buf b;
  app_t *a;
  int first = 1, rc;
  sb_init(&b);
  sb_str(&b, "{\"off\":[");
  for (a = g_apps; a; a = a->next) if (!a->on) { if (!first) sb_str(&b, ","); sb_json(&b, a->name); first = 0; }
  sb_str(&b, "]}\n");
  pl_mkdirs(OWN);
  rc = b.failed ? -1 : pl_write_all(SETTINGS, b.p, b.len);
  sb_free(&b);
  return rc;
}

int token_load(char token[17])
{
  int i;
  token[0] = 0;
  for (i = 0; i < 2; i++) {
    char *t = pl_read_all(i ? TOKEN ".tmp" : TOKEN, 0, 200);
    int ok = t && token_sound(t);
    if (ok) st_copy(token, 17, t);
    pl_free(t);
    if (ok) return 0;
  }
  return -1;
}

int token_save(const char *token) { pl_mkdirs(OWN); return pl_write_all(TOKEN, token, st_len(token)); }

void token_forget(void) { pl_delete(TOKEN); pl_delete(TOKEN ".tmp"); }

void server_load(char *url, u32 cap)
{
  int i;
  for (i = 0; i < 2; i++) {
    char *t = pl_read_all(i ? SERVER ".tmp" : SERVER, 0, 400);
    int ok = t && http_server_text(url, cap, t) == 0;
    pl_free(t);
    if (ok) return;
  }
  http_server_shipped(url, cap);
}

int server_save(const char *url) { pl_mkdirs(OWN); return pl_write_all(SERVER, url, st_len(url)); }
