/* scan.c - finds the logs, and knows each one again.
 *
 * The apps rename their logs at each start (view.log becomes view.1.log, that one view.2.log, and so on: ihu/applog.h). So a
 * log is not known by its name but by the time it was made and its first bytes. A renamed one goes on in the same upload.
 *
 * Files are only opened for a moment, to read, with others free to write. While one is open its app cannot rename it. */
#include "track.h"
#include <bearssl.h>

#define FILES_MOST 3000u
#define TICKS(s) ((s) * g_opts.second)

typedef struct found { struct found *next; char *name; u32 size; pl_time made, written; u8 done; } found;
typedef struct { u8 b[HEAD_MOST]; u32 n, size; } head;

static found *g_found;
static u32 g_nfound, g_many;
static char *g_twice;                                 /* files that at the last look seemed to be there twice: "\napp\file\n\napp\file\n" */

void log_path(char *out, u32 cap, const char *app, const char *file) 
{
  if (st_eq(app, USB)) st_fmt(out, cap, "\\%s", file); else st_fmt(out, cap, LOGS "\\%s\\%s", app, file);
}

static int is_log(const char *n)
{
  u32 l = st_len(n);
  return l > 4 && st_ieq(n + l - 4, ".log");
}

static void on_folder(void *ctx, const pl_entry *e)
{
  app_t *a;
  (void)ctx;
  if (!e->isdir) return;
  a = st_ieq(e->name, USB) ? 0 : app_get(e->name);
  if (a) a->present = 2;                              /* 2: seen in this look */
}

static char g_dir[700];                               /* sticks: what goes before the names, "UH1\Weather-logs\" */

static void on_file(void *ctx, const pl_entry *e)
{
  char name[1500];
  found *f;
  if (e->isdir || !is_log(e->name)) return;
  ++*(u32 *)ctx;
  if (e->size == 0xFFFFFFFFu) return;                 /* 4 GB: no log of ours, and more than the server takes */
  if (g_nfound >= FILES_MOST) { g_many = 1; return; }
  f = pl_alloc(sizeof *f);
  st_fmt(name, sizeof name, "%s%s", g_dir, e->name);
  if (f) f->name = dup_text(name);
  if (!f || !f->name) { pl_free(f); g_many = 1; return; }
  f->size = e->size; f->made = e->made; f->written = e->written;
  f->next = g_found; g_found = f; g_nfound++;
}

static void forget_found(void)
{
  while (g_found) { found *f = g_found; g_found = f->next; pl_free(f->name); pl_free(f); }
  g_nfound = 0;
}

static void head_hash(const u8 *b, u32 n, char hex[65])
{
  br_sha256_context c;
  u8 h[32];
  br_sha256_init(&c);
  br_sha256_update(&c, b, n);
  br_sha256_out(&c, h);
  st_hex(hex, h, 32);
}

static int head_read(pl_file f, head *h)
{
  int n;
  h->size = pl_size(f);
  if (h->size == 0xFFFFFFFFu) return -1;
  n = pl_read(f, h->b, HEAD_MOST);
  if (n < 0) return -1;
  h->n = (u32)n;
  return 0;
}

static int head_is(const log_t *r, const head *h)
{
  char hex[65];
  if (!r->hlen || h->n < r->hlen) return 0;
  head_hash(h->b, r->hlen, hex);
  return st_eq(hex, r->hash);
}

static int same_time(pl_time a, pl_time b) { return a.lo == b.lo && a.hi == b.hi; }

/* The same time of making. A disk that keeps local time shows another one after the clock is set to summer time or to another
 * zone: then all files have moved by the same whole quarters of an hour. */
static int same_made(pl_time a, pl_time b)
{
  u32 x = pl_time_unix(a), y = pl_time_unix(b), d = x > y ? x - y : y - x;
  return same_time(a, b) || (d && d <= 26u * 3600u && d % 900u == 0);
}

static int fits(const log_t *r, const found *f, const head *h)
{
  return same_made(r->made, f->made) && h->size >= r->size && h->size >= r->base + r->sent && head_is(r, h);
}

static void take(log_t *r, const found *f, const head *h)
{
  u32 now = pl_unix();
  if (!st_eq(r->name, f->name)) {
    char *n = dup_text(f->name);
    if (n) { pl_free(r->name); r->name = n; g_dirty = 1; }
  }
  if (!same_time(r->made, f->made)) { r->made = f->made; g_dirty = 1; }
  if (r->hlen < HEAD_MOST && h->n > r->hlen) { r->hlen = h->n; head_hash(h->b, h->n, r->hash); g_dirty = 1; }
  if (h->size != r->size) { r->size = h->size; r->changed = now; g_dirty = 1; }
  if (r->changed > now) { r->changed = now; g_dirty = 1; }      /* the clock was set back */
  r->lsize = f->size; r->written = f->written;
  r->seen = 1; r->stale = 0; r->missing = 0; r->shrunk = 0;
  r->looked = pl_ticks() | 1u;
}

/* The folder's list is not enough for a log that is being written: it may show an old size until the file is closed. */
static int look_inside(const log_t *r, const found *f)
{
  return r->stale || !r->looked || !same_time(r->written, f->written) || r->lsize != f->size
      || pl_unix() - r->changed < 3600u || pl_ticks() - r->looked >= TICKS(300u);
}

static int twice_before(const char *app, const char *file)
{
  char key[1700];
  st_fmt(key, sizeof key, "\n%s\\%s\n", app, file);
  return g_twice && st_find(g_twice, key) != 0;
}

/* The apps copy their logs to a stick, some the very file that is in the folder they share. */
static int on_the_disk(const head *h)
{
  log_t *r;
  for (r = g_logs; r; r = r->next) if (!r->app->usb && r->hlen >= 64u && r->size >= h->size && head_is(r, h)) return 1;
  return 0;
}

static void files_of(app_t *a, st_buf *twice)
{
  static head h;
  static char path[1700];
  found *f;
  log_t *r;
  for (r = g_logs; r; r = r->next) if (r->app == a) r->seen = 0;
  for (f = g_found; f; f = f->next)
    for (r = g_logs; r; r = r->next)
      if (r->app == a && !r->closing && !r->seen && st_eq(r->name, f->name) && same_time(r->made, f->made) && !look_inside(r, f)) { r->seen = 1; r->missing = 0; f->done = 1; break; }
  for (f = g_found; f; f = f->next) {
    log_t *best = 0, *twin = 0, *named = 0;
    pl_file file;
    int bad;
    if (f->done) continue;
    log_path(path, sizeof path, a->name, f->name);
    file = pl_open_log(path);
    bad = !file || head_read(file, &h);
    pl_close(file);
    for (r = g_logs; r; r = r->next) {
      if (r->app != a || r->closing) continue;
      if (st_eq(r->name, f->name) && same_time(r->made, f->made)) named = r;
      if (bad || !h.n || !fits(r, f, &h)) continue;
      if (r->seen) twin = r;
      else if (!best || st_eq(r->name, f->name)) best = r;
    }
    if (bad) {                                        /* its app does not let anybody read it just now: nothing is known about it */
      if (named && !named->seen) { named->seen = 1; named->missing = 0; }
      continue;
    }
    if (!h.n) continue;
    if (a->usb && !best && !twin) {
      if (on_the_disk(&h)) continue;                  /* a copy of a run that is uploaded from the car's own disk */
      if (named && h.size < named->size && head_is(named, &h)) {      /* most likely an app is just writing its copy anew */
        if (!named->shrunk) { named->shrunk = pl_ticks() | 1u; continue; }      /* not compared at once: | 1 may lie a moment ahead */
        if (pl_ticks() - named->shrunk < TICKS(90u)) continue;
      }
    }
    pl_lock();
    if (best) take(best, f, &h);
    else if (twin && !twice_before(a->name, f->name)) {
      /* The same file under two names: most likely it was renamed while the folder was being listed. The next look will tell. */
      if (!twice->len) sb_str(twice, "\n");
      sb_str(twice, a->name); sb_str(twice, "\\"); sb_str(twice, f->name); sb_str(twice, "\n\n");
    } else if ((r = pl_alloc(sizeof *r)) != 0) {
      u32 now = pl_unix(), w = pl_time_unix(f->written);
      r->app = a; r->made = f->made;
      r->name = dup_text(f->name);
      if (!r->name) pl_free(r);
      else {
        take(r, f, &h);
        r->changed = w && w < now ? w : now;
        r->next = g_logs; g_logs = r;
        g_dirty = 1;
      }
    }
    pl_unlock();
  }
}

/* A log that was not found is only given up when it is missing twice in a row, some time apart: a file that is being renamed can
 * be missing from one list, and a drive that is going away too. */
static void not_found(app_t *a)
{
  log_t *r, *next;
  u32 t = pl_ticks();
  for (r = g_logs; r; r = next) {
    next = r->next;
    if (r->app != a || r->closing || r->seen) continue;
    if (!r->missing) { r->missing = t | 1u; continue; }
    if (t - r->missing < TICKS(8u)) continue;
    pl_lock();
    g_dirty = 1;
    r->closing = 1;
    if (!r->url || r->finished) log_free(r);
    pl_unlock();
  }
}

int scan(void)
{
  app_t *a, **at;
  log_t *r;
  st_buf twice;
  int rc = 0;
  for (a = g_apps; a; a = a->next) if (a->present && !a->usb) a->present = 1;
  g_dir[0] = 0;
  if (!pl_isdir(LOGS)) return -1;                     /* the drive is not there, or no app has written yet: that says nothing about the logs */
  pl_lock();
  rc = pl_list(LOGS, on_folder, 0);
  pl_unlock();
  if (rc || !pl_isdir(LOGS)) return -1;
  sb_init(&twice);
  g_many = 0;
  for (a = g_apps; a; a = a->next) {
    char path[1000];
    u32 n = 0;
    if (a->usb) continue;
    if (a->present == 2) {
      st_fmt(path, sizeof path, LOGS "\\%s", a->name);
      if (pl_list(path, on_file, &n) == 0) { files_of(a, &twice); if (!g_many) not_found(a); } else rc = -1;
      a->files = n;
      forget_found();
    } else if (pl_isdir(LOGS)) {                      /* its folder is gone */
      for (r = g_logs; r; r = r->next) if (r->app == a) r->seen = 0;
      a->present = 0;
      a->files = 0;
      not_found(a);
    }
  }
  if (g_many) pl_trace("there are more logs than this app can follow");
  pl_free(g_twice); g_twice = twice.p;
  pl_lock();
  for (at = &g_apps; (a = *at) != 0; ) {              /* an app that is gone, with nothing left to do */
    for (r = g_logs; r && r->app != a; r = r->next) {}
    if (a->present || a->usb || r || !a->on || a->last_ok) { at = &a->next; continue; }
    *at = a->next;
    if (g_last_app == a) g_last_app = 0;
    pl_free(a->name); pl_free(a);
  }
  pl_unlock();
  return rc;
}

/* ---- USB sticks ---------------------------------------------------------------------
 *
 * Where apps put their logs on a stick: in its root (Doom-view.log), in a folder (Weather-logs, SensusAuto), and in numbered folders in
 * one (SPAppstore-logs\0001). Somebody may also have copied homebrew\logs\<App>. Nothing deeper is looked at: a stick with music
 * has many folders. A stick that is pulled out says nothing about its logs: they are kept in mind, and go on when it is back. */

#define STICK_LOGS_MOST 1000u                         /* so many are kept in mind */

typedef struct { char *name[200]; u32 n; } folders;
static folders g_sticks, g_sub, g_deep;

static void on_sub(void *ctx, const pl_entry *e)
{
  folders *f = ctx;
  if (!e->isdir || f->n >= sizeof f->name / sizeof f->name[0]) return;
  f->name[f->n] = dup_text(e->name);
  if (f->name[f->n]) f->n++;
}

static void drop(folders *f) { while (f->n) pl_free(f->name[--f->n]); }

static void logs_in(const char *dir, u32 *n)          /* "UH1\Weather-logs" */
{
  char path[720];
  st_fmt(path, sizeof path, "\\%s", dir);
  st_fmt(g_dir, sizeof g_dir, "%s\\", dir);
  pl_list(path, on_file, n);
}

static void folders_in(const char *dir, folders *f)
{
  char path[720];
  drop(f);
  st_fmt(path, sizeof path, "\\%s", dir);
  pl_list(path, on_sub, f);
}

void scan_sticks(void)
{
  static u32 looked, before;
  static char dir[600], deep[700];
  static st_buf twice;
  app_t *a;
  log_t *r, *old;
  u32 i, k, m, n = 0, mark = 1;
  pl_lock(); a = app_get(USB); pl_unlock();
  if (!a) return;
  drop(&g_sticks);
  pl_list_sticks(on_sub, &g_sticks);
  for (i = 0; i < g_sticks.n; i++) for (k = 0; g_sticks.name[i][k]; k++) mark = mark * 31u + (u8)g_sticks.name[i][k];
  if (g_sticks.n && a->on && mark == before && looked && pl_ticks() - looked < TICKS(60u)) return;      /* a stick is slow, and what is on it seldom changes */
  before = mark; looked = pl_ticks() | 1u;
  for (i = 0; i < g_sticks.n && a->on; i++) {
    logs_in(g_sticks.name[i], &n);
    folders_in(g_sticks.name[i], &g_sub);
    for (k = 0; k < g_sub.n; k++) {
      u32 l = st_len(g_sub.name[k]);
      int home = st_ieq(g_sub.name[k], "homebrew");
      st_fmt(dir, sizeof dir, "%s\\%s%s", g_sticks.name[i], g_sub.name[k], home ? "\\logs" : "");
      if (!home) logs_in(dir, &n);
      if (!home && !(l > 5 && st_ieq(g_sub.name[k] + l - 5, "-logs"))) continue;
      folders_in(dir, &g_deep);
      for (m = 0; m < g_deep.n; m++) { st_fmt(deep, sizeof deep, "%s\\%s", dir, g_deep.name[m]); logs_in(deep, &n); }
    }
  }
  g_dir[0] = 0;
  sb_init(&twice);
  files_of(a, &twice);
  sb_free(&twice);
  forget_found();
  drop(&g_sub); drop(&g_deep);
  pl_lock();
  a->files = n;
  a->present = g_sticks.n != 0;
  for (r = g_logs, k = 0; r; r = r->next) if (r->app == a) { r->missing = r->seen ? 0 : pl_ticks() | 1u; k++; }
  while (k > STICK_LOGS_MOST) {                       /* the oldest that has nothing left to do */
    for (r = g_logs, old = 0; r; r = r->next) if (r->app == a && r->missing && (r->finished || !r->url) && (!old || r->changed < old->changed)) old = r;
    if (!old) break;
    log_free(old); g_dirty = 1; k--;
  }
  pl_unlock();
}

int log_read(log_t *r, u8 *buf, u32 n)
{
  static head h;
  static char path[1700];
  pl_entry e;
  pl_file f;
  u32 pos = r->base + r->sent;
  int got = -1;
  log_path(path, sizeof path, r->app->name, r->name);
  if (pl_stat(path, &e) || !same_time(e.made, r->made)) return -1;
  f = pl_open_log(path);
  if (!f) return -1;
  /* checked in the same open file that is then read: a rename in between cannot mix two logs */
  if (head_read(f, &h) == 0 && h.size >= pos && h.size >= r->size && head_is(r, &h) && pl_seek(f, pos) == 0) {
    if (n > h.size - pos) n = h.size - pos;
    got = pl_read(f, buf, n);
  }
  pl_close(f);
  return got > 0 ? got : -1;
}

int log_idle(log_t *r)
{
  log_t *o;
  u32 now = pl_unix();
  if (now < r->changed || now - r->changed < g_opts.idle) return 0;
  if (r->app->usb) return 1;                          /* on a stick nothing newer has to come */
  for (o = g_logs; o; o = o->next)
    if (o->app == r->app && o != r && !o->closing && (o->written.hi > r->written.hi || (o->written.hi == r->written.hi && o->written.lo > r->written.lo))) return 1;
  return 0;
}

int dump_logs_to_stick(u32 *copied, char *err, u32 errcap)
{
  static u8 buf[2048];
  static char src[700], dst_dir[700], dst[800];
  folders sticks = {0};
  typedef struct { char *app; char *name; } item_t;
  item_t *items = 0;
  u32 count = 0, i, n = 0;
  log_t *r;
  int rc = 0;

  if (copied) *copied = 0;
  if (err && errcap) err[0] = 0;
  pl_list_sticks(on_sub, &sticks);
  if (sticks.n == 0) {
    drop(&sticks);
    if (err && errcap) st_copy(err, errcap, "No USB stick in the car.");
    return -1;
  }

  pl_lock();
  for (r = g_logs; r; r = r->next) if (!r->app->usb && !r->closing && !r->missing) count++;
  if (count > 0) {
    items = (item_t *)pl_alloc(count * (u32)sizeof(item_t));
    if (items) {
      i = 0;
      for (r = g_logs; r && i < count; r = r->next) {
        if (r->app->usb || r->closing || r->missing) continue;
        items[i].app = dup_text(r->app->name);
        items[i].name = dup_text(r->name);
        if (!items[i].app || !items[i].name) { pl_free(items[i].app); pl_free(items[i].name); break; }
        i++;
      }
      count = i;
    } else {
      count = 0;
      rc = -1;
      if (err && errcap) st_copy(err, errcap, "Out of memory.");
    }
  }
  pl_unlock();

  for (i = 0; i < count; i++) {
    pl_file sf, df;
    int got;
    log_path(src, sizeof src, items[i].app, items[i].name);
    st_fmt(dst_dir, sizeof dst_dir, "\\%s\\" ST_APP "-dump\\%s", sticks.name[0], items[i].app);
    pl_mkdirs(dst_dir);
    st_fmt(dst, sizeof dst, "%s\\%s", dst_dir, items[i].name);
    sf = pl_open_log(src);
    if (!sf) continue;
    df = pl_open(dst, 1);
    if (!df) {
      pl_close(sf);
      rc = -1;
      if (err && errcap && !err[0]) st_copy(err, errcap, "Could not write to the USB stick.");
      continue;
    }
    while ((got = pl_read(sf, buf, sizeof buf)) > 0) {
      if (pl_write(df, buf, (u32)got) != 0) {
        rc = -1;
        if (err && errcap && !err[0]) st_copy(err, errcap, "Could not write to the USB stick.");
        break;
      }
    }
    pl_close(df);
    pl_close(sf);
    n++;
  }

  for (i = 0; i < count; i++) { pl_free(items[i].app); pl_free(items[i].name); }
  pl_free(items);
  pl_log("dumped %u log(s) to \\\\%s\\" ST_APP "-dump", n, sticks.name[0]);
  drop(&sticks);
  if (copied) *copied = n;
  return rc;
}
