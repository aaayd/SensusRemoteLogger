/* sender.c - RemoteLogger itself: when what is uploaded, what each answer of the server means, and what the screen is told.
 *
 *   GET  /api/state                 everything the screen shows
 *   POST /api/now                   look at once, and try at once
 *   POST /api/server?value=         where the logs go; another server needs another token, and gets all logs from their beginning
 *   POST /api/token?value=          a new token: tried first, kept if the server takes it
 *   POST /api/app?name=&on=0|1      the switch of one app
 *   POST /api/boot?on=0|1           start with the car (boot.c)
 *   POST /api/stop                  ends the service, until the app is opened again
 *
 * One thread does all of it. What it does goes in rounds: look at the folders, then one connection for everything that is due. The
 * unit's permit for the network is asked for at the start of a round and given back at its end, as Homebrew does. */
#include "track.h"
#include "net/net.h"
#include "net/roots.h"

#define S(s) ((u32)(s) * g_opts.second)               /* a waiting time in seconds, as ticks */
#define LOOK S(10u)                                    /* between two looks at the folders */
#define WAIT S(10u)                                    /* a log with a little that is new waits this long */
#define ENOUGH (256u * 1024u)                          /* one with this much does not */
#define CHUNK_MOST (1024u * 1024u)
#define CHUNK_LEAST (64u * 1024u)
#define ROUND_MOST S(300u)

enum { TOKEN_NONE, TOKEN_UNCHECKED, TOKEN_OK, TOKEN_BAD };
enum { HALT_NO, HALT_TOKEN, HALT_FORBIDDEN };
enum { DO_NOTHING, DO_HEAD, DO_CREATE, DO_PATCH, DO_FINISH, DO_AGAIN, DO_DROP };

/* written by the sender's thread under pl_lock, read by the screen's */
static struct {
  int drive, loaded, token, halt, connected, busy;
  char problem[240], last_error[240];                 /* "": none now; the last one there was */
  u32 last_error_at, last_ok;
  char server[320];                                   /* "": none is set yet */
} g;

/* the sender's thread only */
static char g_key[17];
static u32 g_wait, g_wait_ms, g_fails, g_chunk = ENOUGH, g_chunk_most = CHUNK_MOST, g_turn, g_scanned, g_saved, g_started;
static int g_must_save, g_look, g_force, g_paused;
static u8 *g_buf;

/* from the screen, under pl_lock */
static struct { int now, stop, settings, testing, moving, dumping; char token[17], server[320]; char token_error[200]; } g_ask;

static int stopping(void) { return __atomic_load_n(&g_ask.stop, __ATOMIC_ACQUIRE); }

/* ---- problems --------------------------------------------------------------------- */

/* The same problem again is not written again: this log is uploaded too. */
static void problem(const char *text, const char *detail)
{
  if (stopping()) return;
  if (!st_eq(g.problem, text)) pl_log("problem: %s [%s]", text, detail);
  pl_lock();
  st_copy(g.problem, sizeof g.problem, text);
  st_copy(g.last_error, sizeof g.last_error, text);
  g.last_error_at = pl_unix();
  g.connected = 0;
  pl_unlock();
  if (g_fails >= 3) pl_detail = 0;                    /* the first tries are written in full */
}

static void worked(void)
{
  if (g.problem[0]) pl_log("working again");
  else if (!g_started) pl_log("connected to the log server");
  g_started = 1;
  pl_lock();
  g.problem[0] = 0;
  g.connected = 1;
  g.last_ok = pl_unix();
  if (g_key[0]) g.token = TOKEN_OK;
  pl_unlock();
  g_fails = 0; g_wait_ms = 0; g_paused = 0;
  pl_detail = 0;
}

static void wait_for(u32 ms) { g_wait = pl_ticks(); g_wait_ms = ms ? ms : 1; }

/* 5 s, then twice as long each time up to 5 minutes, each a quarter shorter or longer by chance */
static void back_off(u32 at_least)
{
  u32 ms = S(5u) << (g_fails < 6 ? g_fails : 6), dice = 0;
  g_fails++;
  if (ms > S(300u)) ms = S(300u);
  pl_random((u8 *)&dice, sizeof dice);
  ms = ms - ms / 4u + dice % (ms / 2u + 1u);
  wait_for(ms > at_least ? ms : at_least);
}

static const char *trouble_text(int t)
{
  if (http_plain() && (t == NET_NAME || t == NET_ROUTE || t == NET_SILENT)) return "Your server at home cannot be reached. Uploads go on when the car is on your home network";
  switch (t) {
  case NET_NAME: return "No internet connection yet";
  case NET_ROUTE: return "No internet connection";
  case NET_BLOCKED: return permit_view() ? "The car's firewall refused the connection" : "Open RemoteLogger: the car only lets it go online while its screen is running";
  case NET_SILENT: return "The log server did not answer in time";
  case NET_LOST: return "The connection was lost";
  case NET_CLOCK: return "The car's date or time is wrong, so the secure connection cannot be checked";
  case NET_CERT: return "The log server could not prove who it is, so nothing was sent";
  case NET_TLS: return "The secure connection failed";
  case NET_MEMORY: return "Not enough memory";
  default: return "The log server gave an answer that makes no sense";
  }
}

/* ---- what is to be done with one log ------------------------------------------------ */

static u32 place(const log_t *r) { return r->base + r->sent; }
static int held(const log_t *r) { return r->hold && (int)(pl_ticks() - r->hold) < 0; }
static void hold(log_t *r, u32 ms) { r->hold = (pl_ticks() + ms) | 1u; }

static int next_step(log_t *r)
{
  u32 pos = place(r), t = pl_ticks();
  if (!r->app->on || held(r)) return DO_NOTHING;
  if (r->closing) return !r->url || r->finished ? DO_DROP : r->verify ? DO_HEAD : DO_FINISH;
  if ((r->stale || r->missing) && !(r->app->usb && r->size <= pos)) return DO_NOTHING;      /* of a stick that is out, a finished upload can still be ended */
  if (r->size > pos) {
    if (!g_force && r->size - pos < ENOUGH && r->last && t - r->last < WAIT) return DO_NOTHING;
    if (r->finished) return DO_AGAIN;
    if (!r->url) return DO_CREATE;
    if (r->verify) return DO_HEAD;
    return r->sent >= g_opts.most ? DO_FINISH : DO_PATCH;
  }
  if (r->url && !r->finished && (r->sent >= g_opts.most || log_idle(r))) return r->verify ? DO_HEAD : DO_FINISH;
  return DO_NOTHING;
}

/* The apps take turns, and in an app the log that has waited longest. */
static log_t *next_log(void)
{
  app_t *a = g_last_app ? g_last_app->next : g_apps;
  u32 i, n = 0;
  for (app_t *c = g_apps; c; c = c->next) n++;
  for (i = 0; i <= n; i++) {
    log_t *r, *best = 0;
    if (!a) a = g_apps;
    if (!a) return 0;
    for (r = g_logs; r; r = r->next)
      if (r->app == a && (!best || (int)(r->turn - best->turn) < 0) && next_step(r) != DO_NOTHING) best = r;
    if (best) { g_last_app = a; return best; }
    a = a->next;
  }
  return 0;
}

static void begin_anew(log_t *r)
{
  pl_lock();
  pl_free(r->url); r->url = 0;
  r->sent = 0; r->verify = 0; r->finished = 0; r->foreign = 0; r->conflicts = 0;
  pl_unlock();
  g_dirty = g_must_save = 1;
}

/* The answer was not the one hoped for. 1: go on with the next, 0: this round is over */
static int refused(log_t *r, int step, u32 sent, const http_res *res)
{
  char detail[240], text[160];
  if (step == DO_PATCH || step == DO_FINISH) r->verify = 1;      /* part of it may have arrived: ask before going on */
  if (!res->status) {
    if (step == DO_PATCH && (res->trouble == NET_LOST || res->trouble == NET_SILENT) && g_chunk > CHUNK_LEAST) g_chunk /= 2u;
    problem(trouble_text(res->trouble), res->why);
    back_off(0);
    return 0;
  }
  st_fmt(detail, sizeof detail, "status %u to %s for %s\\%s", res->status, step == DO_HEAD ? "HEAD" : step == DO_CREATE ? "POST" : "PATCH", r->app->name, r->name);
  switch (res->status) {
  case 401:
    problem(g_key[0] ? "The log server does not accept the token. Enter a new one" : "The log server wants a token. Enter it in Settings", detail);
    pl_lock(); g.halt = HALT_TOKEN; g.token = TOKEN_BAD; pl_unlock();
    return 0;
  case 403:
    if (r->foreign && step != DO_CREATE) { begin_anew(r); return 1; }      /* it belongs to the token from before */
    problem("The log server does not allow this app to upload", detail);
    pl_lock(); g.halt = HALT_FORBIDDEN; pl_unlock();
    return 0;
  case 404: case 410:
    if (step == DO_CREATE) break;
    begin_anew(r);                                     /* the server has lost it: once more from where it began */
    return 1;
  case 409:
    if (step == DO_CREATE) break;
    r->verify = 1;
    if (++r->conflicts > 3) hold(r, S(60u));
    return 1;
  case 423:                                            /* the server still holds it for a connection that was lost a moment ago */
    r->verify = r->url != 0;
    hold(r, S(10u));
    return 1;
  case 413:
    if (step != DO_PATCH) break;
    if (sent > CHUNK_LEAST) g_chunk = g_chunk_most = sent / 2u < CHUNK_LEAST ? CHUNK_LEAST : sent / 2u;
    else if (r->sent) r->odd = 1;                      /* not even a small piece: this upload is full, end it and begin another */
    else { problem("The log server takes no more data for one of the logs", detail); hold(r, S(3600u)); }
    return 1;
  case 429:
    problem("The log server asks for a pause", detail);
    back_off(res->retry_after < 300u ? S(res->retry_after) : S(300u));
    return 0;
  case 507:
    problem("The log server's storage is full. Trying again every hour", detail);
    g_paused = 1;
    wait_for(S(3600u));
    return 0;
  default: break;
  }
  if (res->status >= 500) {
    problem("The log server has a problem", detail);
    back_off(0);
    return 0;
  }
  st_fmt(text, sizeof text, "The log server did not take a log of %s (%u)", r->app->name, res->status);      /* one odd log must not stop the others */
  problem(text, detail);
  r->verify = r->url != 0;
  hold(r, S(300u));
  return 1;
}

static int not_saved(void)
{
  problem("The app cannot save to the car's disk, so nothing is uploaded", "state");
  wait_for(S(30u));
  return 0;
}

/* one request for one log. 1: go on, 0: this round is over */
static int act(log_t *r)
{
  static http_res res;
  int step = next_step(r);
  u32 n, left;
  r->turn = ++g_turn;
  switch (step) {

  case DO_DROP:
    pl_lock(); log_free(r); pl_unlock();
    g_dirty = 1;
    return 1;

  case DO_AGAIN:                                       /* it grew after its upload had ended: another upload for the rest */
    pl_lock(); r->base += r->sent; pl_unlock();
    begin_anew(r);
    return 1;

  case DO_CREATE:
    if (r->app->usb) {                                 /* UH1\Weather-logs\view.log -> Weather-logs_view.log: the number of the stick means nothing */
      char name[800];
      u32 i = 0, k = 0;
      while (r->name[i] && r->name[i] != '\\') i++;
      if (r->name[i]) i++;
      for (; r->name[i] && k + 1 < sizeof name; i++) name[k++] = r->name[i] == '\\' ? '_' : r->name[i];
      name[k] = 0;
      tus_create(USB, name, r->base, &res);
    } else tus_create(r->app->name, r->name, r->base, &res);
    if (res.status != 201) return refused(r, step, 0, &res);
    pl_lock();
    r->url = dup_text(res.location);
    r->sent = 0; r->verify = 0; r->foreign = 0;
    pl_unlock();
    worked();
    g_dirty = g_must_save = 1;                         /* the address has to be on the disk before any data goes there */
    return state_save() ? not_saved() : (g_must_save = 0, 1);

  case DO_HEAD:
    tus_head(r->url, &res);
    if (res.status != 200 || !res.has_offset) {
      if (res.status >= 200 && res.status < 300) { res.status = 0; res.trouble = NET_ANSWER; st_copy(res.why, sizeof res.why, "HEAD without Upload-Offset"); }
      return refused(r, step, 0, &res);
    }
    worked();
    pl_lock();
    if (res.offset != r->sent) g_dirty = 1;
    r->sent = res.offset;
    r->verify = 0; r->foreign = 0;
    if (res.has_length && !res.deferred) { r->finished = 1; g_must_save = g_dirty = 1; }     /* our last request had arrived after all */
    if (!r->closing && (place(r) < r->base || place(r) > r->size)) { r->closing = 1; g_dirty = 1; g_look = 1; }      /* more than the file has: another file's */
    pl_unlock();
    return 1;

  case DO_PATCH:
    if (g_must_save) { if (state_save()) return not_saved(); g_must_save = 0; }
    left = g_opts.most - r->sent;
    n = r->size - place(r);
    if (n > g_chunk) n = g_chunk;
    if (n > left) n = left;
    {
      int got = log_read(r, g_buf, n);
      u32 t0 = pl_ticks();
      if (got < 0) { r->stale = 1; hold(r, WAIT); g_look = 1; return 1; }        /* renamed, replaced or not to be opened: look again */
      n = (u32)got;
      if (r->odd) { r->odd = 0; n = 0; tus_patch(r->url, r->sent, "", 0, 1, &res); step = DO_FINISH; }
      else tus_patch(r->url, r->sent, g_buf, n, 0, &res);
      if (res.status != 204) {
        if (res.status >= 200 && res.status < 300) { r->verify = 1; return 1; }
        return refused(r, step, n, &res);
      }
      if (step == DO_FINISH) { pl_lock(); r->finished = 1; pl_unlock(); g_dirty = g_must_save = 1; return 1; }
      worked();
      if (pl_ticks() - t0 < S(15u) && n == g_chunk && g_chunk * 2u <= g_chunk_most) g_chunk *= 2u;
    }
    pl_lock();
    r->last = pl_ticks() | 1u;
    r->app->last_ok = pl_unix();
    if (res.has_offset && res.offset == r->sent + n) { r->sent += n; r->conflicts = 0; }
    else r->verify = 1;                                /* not a clear yes */
    pl_unlock();
    g_dirty = 1;
    return 1;

  case DO_FINISH:
    tus_patch(r->url, r->sent, "", 0, 1, &res);
    if (res.status != 204) {
      if (res.status >= 200 && res.status < 300) { r->verify = 1; hold(r, WAIT); return 1; }
      return refused(r, step, 0, &res);
    }
    worked();
    pl_lock(); r->finished = 1; pl_unlock();
    g_dirty = g_must_save = 1;
    return 1;
  }
  return 1;
}

/* ---- rounds ------------------------------------------------------------------------- */

static int clock_ok(void)
{
  char now[40], text[200];
  if (http_plain() || !clock_wrong()) return 1;       /* only a certificate is judged by the clock */
  st_time(now, sizeof now, pl_unix(), 1);
  st_fmt(text, sizeof text, "The car's clock is wrong (it says %s). Uploads start when it is right", now);
  if (!st_starts(g.problem, "The car's clock")) problem(text, "clock");
  wait_for(S(30u));
  return 0;
}

static void a_round(void)
{
  static http_res res;
  u32 t0 = pl_ticks();
  log_t *r = next_log();
  if (!r || !clock_ok()) return;
  pl_lock(); g.busy = 1; pl_unlock();
  pl_allow_out(http_port());
  if (http_open(&res)) { problem(trouble_text(res.trouble), res.why); back_off(0); }
  else while (r && act(r) && !stopping() && !g_ask.testing && !g_ask.moving && pl_ticks() - t0 < ROUND_MOST && pl_isdir(DRIVE)) r = next_log();
  http_close();
  permit_release();
  if (g_must_save && state_save() == 0) g_must_save = 0;
  pl_lock(); g.busy = 0; pl_unlock();
}

/* The screen gave a token. It is tried; one the server refuses is not kept. */
static void try_token(void)
{
  static http_res res;
  char t[17];
  const char *error = "";
  int same, good = 0, keep = 1;
  pl_lock(); st_copy(t, sizeof t, g_ask.token); pl_unlock();
  same = st_eq(t, g_key);
  http_token(t);
  if (!http_plain() && clock_wrong()) error = "Saved. It will be tried once the car's clock is right";
  else {
    pl_allow_out(http_port());
    tus_options(&res);
    http_close();
    permit_release();
    if (res.status == 200 || res.status == 204) good = 1;
    else if (res.status == 401) { keep = 0; error = "The log server does not know this token. Check the letters"; }
    else if (res.status == 403) { keep = 0; error = "The log server does not allow this token"; }
    else { error = "Saved. The log server cannot be reached now, so it will be tried later"; if (!res.status) problem(trouble_text(res.trouble), res.why); }
  }
  if (keep && token_save(t)) { keep = 0; error = "The token could not be saved to the car's disk"; }
  if (keep) {
    log_t *r;
    pl_log("a new token was entered%s", good ? ", the server accepts it" : ", not tried yet");
    if (!same) { pl_lock(); for (r = g_logs; r; r = r->next) if (r->url && !r->finished) r->foreign = r->verify = 1; pl_unlock(); g_dirty = 1; }
    st_copy(g_key, sizeof g_key, t);
    if (good) worked();
    pl_lock(); g.token = good ? TOKEN_OK : TOKEN_UNCHECKED; g.halt = HALT_NO; pl_unlock();
    if (good) g_wait_ms = 0;
  } else http_token(g_key);
  pl_lock();
  memset(g_ask.token, 0, sizeof g_ask.token);
  st_copy(g_ask.token_error, sizeof g_ask.token_error, error);
  g_ask.testing = 0;
  pl_unlock();
}

/* The uploads of another server are of no use at this one: those logs begin anew. all: the user has changed the server just now */
static void forget_uploads(int all)
{
  log_t *r, *next;
  pl_lock();
  for (r = g_logs; r; r = next) {
    next = r->next;
    if (!all && (!r->url || tus_url_ok(r->url))) continue;
    g_dirty = 1;
    if (r->closing) { log_free(r); continue; }
    pl_free(r->url); r->url = 0;
    r->base = r->sent = 0; r->finished = r->foreign = r->verify = 0; r->hold = 0; r->conflicts = r->odd = 0;
  }
  pl_unlock();
}

static void move_server(void)
{
  char url[320], before[200];
  int failed, other;
  pl_lock(); st_copy(url, sizeof url, g_ask.server); pl_unlock();
  http_close(); permit_release();
  failed = server_save(url);
  if (!failed) {
    st_copy(before, sizeof before, http_origin());
    pl_lock(); http_server(url); pl_unlock();
    other = !st_eq(before, http_origin());
    if (other) {                                       /* the token is only for the server it was given for */
      forget_uploads(1);
      token_forget();
      memset(g_key, 0, sizeof g_key);
      http_token("");
      g_must_save = 1;
    }
    pl_log("%s", other ? http_plain() ? "the server was changed to one in the home network, not encrypted: all logs are uploaded again" : "the server was changed: a new token is needed, and all logs are uploaded again" : "the server's address was changed");
    pl_lock();
    st_copy(g.server, sizeof g.server, url);
    if (other) g.token = TOKEN_NONE;
    g.halt = HALT_NO; g.connected = 0; g.problem[0] = 0; g.last_error[0] = 0; g.last_error_at = 0; g.last_ok = 0;
    g_ask.token_error[0] = 0;
    pl_unlock();
    g_wait_ms = 0; g_fails = 0; g_started = 0; g_paused = 0;
  } else problem("The app cannot save to the car's disk, so the server is not changed", "server");
  pl_lock(); g_ask.moving = 0; pl_unlock();
}

static void step(void)
{
  static int was_view;
  int there = pl_isdir(DRIVE), view, force;
  if (there != g.drive) { pl_lock(); g.drive = there; pl_unlock(); if (g.loaded) pl_log("the drive is %s", there ? "back" : "gone"); }
  if (!there) return;                                  /* nothing is concluded from a drive that is not there */
  pl_log_share(ST_APP, "service");
  if (!g_ntas) {                                       /* the app lies on the same drive: at the start it may not have been there */
    char path[340];
    st_fmt(path, sizeof path, "%s\\cacert.pem", g_app);
    if (http_load_roots(path) > 0) pl_log("%u trusted certificate roots", g_ntas);
  }
  if (!g.loaded) {
    int ok;
    pl_lock(); ok = state_load() == 0; pl_unlock();
    if (!ok) { pl_sleep(1000); return; }
    {
      char url[320];
      if (g_opts.server[0]) http_server_text(url, sizeof url, g_opts.server); else server_load(url, sizeof url);
      pl_lock();
      if (url[0] && http_server(url)) st_copy(g.server, sizeof g.server, url);
      pl_unlock();
      if (g.server[0]) forget_uploads(0);
    }
    pl_lock();
    if (token_load(g_key) == 0) { http_token(g_key); g.token = TOKEN_UNCHECKED; }
    g.loaded = 1;
    pl_unlock();
    g_look = 1; g_saved = pl_ticks();
    pl_log("ready, %s%s", g.server[0] ? "" : "without a server, ", g_key[0] ? "with a token" : "waiting for a token");
  }
  if (g_ask.moving) move_server();
  if (g_ask.testing) try_token();
  if (g_ask.dumping) { dump_logs_to_stick(0, 0, 0); pl_lock(); g_ask.dumping = 0; pl_unlock(); }
  view = permit_view();
  if (view && !was_view && !g_paused) { g_wait_ms = 0; g_fails = 0; }        /* the screen has come: now the car may let us out */
  was_view = view;
  pl_lock(); force = g_ask.now; g_ask.now = 0; pl_unlock();
  if (force) {
    log_t *r;
    g_wait_ms = 0; g_fails = 0; g_look = 1; g_force = 1;
    for (r = g_logs; r; r = r->next) r->hold = 0;
    pl_lock(); if (g_key[0] || http_plain()) g.halt = HALT_NO; pl_unlock();
  }
  if (g_look || pl_ticks() - g_scanned >= LOOK) { g_look = 0; scan(); scan_sticks(); g_scanned = pl_ticks(); }
  if (g_ask.settings) { pl_lock(); g_ask.settings = settings_save() != 0; pl_unlock(); }
  if (g.server[0] && (g_key[0] || http_plain()) && !g.halt && (!g_wait_ms || pl_ticks() - g_wait >= g_wait_ms)) { a_round(); g_force = 0; }
  if (g_dirty && (g_must_save || pl_ticks() - g_saved >= S(30u))) { g_saved = pl_ticks(); if (state_save() == 0) g_must_save = 0; }
}

static void sender(void *arg)
{
  (void)arg;
  pl_quiet_thread();
  for (;;) {
    step();
    if (stopping()) {
      http_close(); permit_release();
      if (g.loaded && g_dirty) state_save();
      pl_log("stopped from the screen");
      pl_sleep(300);                                   /* the screen gets its answer */
      pl_exit();
    }
    pl_sleep(g_opts.second < 200u ? 20 : 200);
  }
}

void service_start(void)
{
  g_buf = pl_alloc(CHUNK_MOST);
  http_stop_when(stopping);
  if (!g_buf || pl_thread(sender, 0)) pl_log("not enough memory to start");
}

/* ---- the screen ---------------------------------------------------------------------- */

static void state_json(st_buf *b)
{
  static const char *const TOKEN[4] = { "none", "unchecked", "ok", "bad" };
  app_t *a;
  log_t *r;
  u32 gone, left = 0;
  int first = 1;
  pl_lock();
  gone = pl_ticks() - g_wait;
  if (g_wait_ms && gone < g_wait_ms) left = (g_wait_ms - gone) / 1000u + 1u;
  sb_str(b, "{\"version\":"); sb_json(b, ST_VERSION);
  sb_fmt(b, ",\"boot\":%s,\"by_unit\":%s", boot_on() ? "true" : "false", boot_by_unit() ? "true" : "false");
  sb_fmt(b, ",\"now\":%u,\"drive\":%s,\"ready\":%s,\"token\":\"%s\",\"testing\":%s,\"token_error\":", pl_unix(), g.drive ? "true" : "false", g.loaded ? "true" : "false",
         TOKEN[g.token], g_ask.testing || g_ask.moving ? "true" : "false");
  sb_json(b, g_ask.token_error);
  sb_fmt(b, ",\"connected\":%s,\"busy\":%s,\"dumping\":%s,\"halted\":%s,\"retry\":%u,\"last_ok\":%u,\"problem\":", g.connected ? "true" : "false", g.busy ? "true" : "false", g_ask.dumping ? "true" : "false", g.halt ? "true" : "false", left, g.last_ok);
  sb_json(b, g.problem);
  sb_str(b, ",\"last_error\":"); sb_json(b, g.last_error);
  sb_fmt(b, ",\"last_error_at\":%u,\"home\":%s,\"server\":", g.last_error_at, http_plain() ? "true" : "false"); sb_json(b, g.server);
  sb_str(b, ",\"apps\":[");
  for (a = g_apps; a; a = a->next) {
    u32 waiting = 0;
    if (!a->present && !a->usb) continue;
    for (r = g_logs; r; r = r->next) if (r->app == a && !r->closing && !(a->usb && r->missing) && r->size > place(r) && waiting < 0x7fffffffu) waiting += r->size - place(r);
    sb_str(b, first ? "{\"name\":" : ",{\"name\":"); sb_json(b, a->name);
    sb_fmt(b, ",\"usb\":%s,\"present\":%s,\"on\":%s,\"files\":%u,\"waiting\":%u,\"last\":%u}", a->usb ? "true" : "false", a->present ? "true" : "false", a->on ? "true" : "false", a->files, waiting, a->last_ok);
    first = 0;
  }
  sb_str(b, "]}");
  pl_unlock();
}

int service_get(const char *path, const char *q, st_buf *b)
{
  (void)q;
  if (!st_eq(path, "/api/state")) return 0;
  state_json(b);
  return 1;
}

const char *service_post(const char *path, const char *q, int *known)
{
  static char v[800];
  const char *error = 0;
  char t[8];
  app_t *a;
  *known = 1;
  if (st_eq(path, "/api/now")) {
    if (!g.server[0] || (g.token == TOKEN_NONE && !http_plain())) return "Enter the server and the token in Settings first.";
    pl_lock(); g_ask.now = 1; pl_unlock();
    return 0;
  }
  if (st_eq(path, "/api/dump")) {
    int has_usb = 0;
    pl_lock();
    if (g_ask.dumping) error = "Already dumping logs to USB.";
    else {
      for (a = g_apps; a; a = a->next) if (a->usb && a->present) { has_usb = 1; break; }
      if (!has_usb) error = "No USB stick in the car.";
      else g_ask.dumping = 1;
    }
    pl_unlock();
    return error;
  }
  if (st_eq(path, "/api/server")) {
    static char url[320];
    query(q, "value", v, sizeof v);
    error = http_server_text(url, sizeof url, v);
    pl_lock();
    if (error) {}
    else if (!g.loaded) error = "The car's disk is not ready yet.";
    else if (g_ask.testing || g_ask.moving) error = "Please wait a moment and try again.";
    else { st_copy(g_ask.server, sizeof g_ask.server, url); g_ask.moving = 1; }
    pl_unlock();
    return error;
  }
  if (st_eq(path, "/api/token")) {
    query(q, "value", v, 80);
    pl_lock();
    if (!token_sound(v)) error = "The token has 16 letters from a to z.";
    else if (!g.loaded) error = "The car's disk is not ready yet.";
    else if (!g.server[0] || g_ask.moving) error = "Enter the server's address first.";
    else if (g_ask.testing) error = "A token is being tried just now.";
    else { st_copy(g_ask.token, sizeof g_ask.token, v); g_ask.token_error[0] = 0; g_ask.testing = 1; }
    memset(v, 0, sizeof v);
    pl_unlock();
    return error;
  }
  if (st_eq(path, "/api/app")) {
    query(q, "name", v, sizeof v); query(q, "on", t, sizeof t);
    pl_lock();
    for (a = g_apps; a && !st_eq(a->name, v); a = a->next) {}
    if (!a) error = "There is no such app.";
    else if (!st_eq(t, "0") && !st_eq(t, "1")) error = "On or off?";
    else { a->on = t[0] == '1'; g_ask.settings = 1; }
    pl_unlock();
    return error;
  }
  if (st_eq(path, "/api/boot")) {
    query(q, "on", t, sizeof t);
    return st_eq(t, "1") ? boot_set(1) : st_eq(t, "0") ? boot_set(0) : "On or off?";
  }
  if (st_eq(path, "/api/stop")) {
    if (boot_by_unit()) return "The car started it and ends it. Turn off Start with the car, then restart the car.";
    __atomic_store_n(&g_ask.stop, 1, __ATOMIC_RELEASE);
    return 0;
  }
  *known = 0;
  return "Unknown address.";
}
