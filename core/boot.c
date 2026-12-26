/* boot.c - "Start with the car", off unless the user turns it on.
 *
 * The unit starts by itself only what an app's manifest names as its service. The package names none. While the switch is on, the
 * line is in the installed manifest: boot_line(), as Homebrew does it (core/store/autostart.c there). So with the switch off
 * nothing of this app runs before somebody opens it, and turning it on needs a service that already runs on this very unit.
 *
 * A service that dies at the car's start may restart the unit, again and again. Hence:
 *   - <data>\boot-try counts the starts by the unit that did not last two minutes. After two in a row the switch goes off.
 *   - a service the unit started never ends by itself. Where it has nothing to do it stays, idle.
 *   - started by the unit although the switch is off (a manifest that could not be changed), it does nothing but try to change it.
 * The choice is <data>\start-with-car. It goes when the app is removed. An update brings a manifest without the line: it is put back
 * the next time the app is opened. */
#include "app.h"

#define LASTED_MS 120000u
#define TRIES_MOST 2u

static char g_data[300];
static int g_on, g_by_unit;

static void data_path(char *out, u32 cap, const char *name) { st_fmt(out, cap, "%s\\%s", g_data, name); }

/* Puts the line that has the unit start the service into a manifest, at the end of [Common], or takes it out.
 * The rest stays as it is, byte for byte. 0: it is as wanted */
static int boot_line(const char *path, int on)
{
  static const char LINE[] = "ServiceProcessName1\t\t= \"" ST_SERVICE "\"";
  char fresh[420], old[420];
  u32 n = 0, w, p, o = 0, at = 0, returns = 0, i;
  int common = 0, there = 0, rc = -1;
  u8 *raw = pl_read_all(path, &n, 65536), *out = raw ? pl_alloc(n + 2u * (sizeof LINE + 8u)) : 0;
  if (!out) { pl_free(raw); return -1; }
  w = n >= 2 && raw[0] == 0xFF && raw[1] == 0xFE ? 2 : 1;               /* UTF-16 or plain text */
  p = o = w == 2 ? 2 : 0;
  memcpy(out, raw, o);                                /* the byte-order mark */
  while (p + w <= n) {
    char head[24];
    u32 from = p, k = 0, cr = 0;
    for (; p + w <= n; p += w) {
      u32 c = raw[p] | (w == 2 ? (u32)raw[p + 1] << 8 : 0);
      if (c == '\n') { p += w; break; }
      if (c == '\r') { cr++; continue; }
      if (k < sizeof head - 1 && (k || (c != ' ' && c != '\t'))) head[k++] = c < 128 ? (char)c : '?';
    }
    head[k] = 0;
    if (head[0] == '[') common = st_istarts(head, "[Common]");
    if (common && (st_istarts(head, "ServiceProcessName") || st_istarts(head, "ServicePriorityLevel"))) { there = 1; if (!on) continue; }
    memcpy(out + o, raw + from, p - from);
    o += p - from;
    if (common && k) { at = o; returns = cr; }                          /* after the last line of [Common] that says something */
  }
  if (on == there) rc = 0;
  else if (!on || at) {
    if (on) {
      u32 len = (u32)(sizeof LINE - 1 + returns + 1) * w, c;
      for (i = o; i-- > at; ) out[i + len] = out[i];
      for (i = 0; i < len / w; i++) {
        c = i < sizeof LINE - 1 ? (u8)LINE[i] : i < sizeof LINE - 1 + returns ? '\r' : '\n';
        out[at + i * w] = (u8)c;
        if (w == 2) out[at + i * w + 1] = 0;
      }
      o += len;
    }
    st_fmt(fresh, sizeof fresh, "%s.new", path);
    st_fmt(old, sizeof old, "%s.old", path);
    pl_delete(old);
    if (pl_write_all(fresh, out, o) == 0 && pl_rename(path, old) == 0) {
      rc = pl_rename(fresh, path);
      if (rc) pl_rename(old, path);
    }
    pl_delete(fresh);
    if (!rc) pl_delete(old);
    pl_log("start with the car: the unit %s the service by itself%s", on ? "starts" : "does not start", rc ? ": the manifest could NOT be changed" : ", from its next start on");
  }
  pl_free(raw); pl_free(out);
  return rc;
}

static int sync_manifest(int on)
{
  char path[340];
  st_fmt(path, sizeof path, "%s\\ManifestFile.ini", g_app);
  return boot_line(path, on);
}

int boot_on(void) { return g_on; }
int boot_by_unit(void) { return g_by_unit; }

const char *boot_set(int on)
{
  char path[340];
  data_path(path, sizeof path, "start-with-car");
  pl_mkdirs(g_data);
  if (on) {
    if (pl_write_all(path, "1", 1)) return "The choice could not be saved.";
    if (sync_manifest(1)) { pl_delete(path); sync_manifest(0); g_on = 0; return "RemoteLogger could not be set to start with the car."; }
  } else {
    if (pl_exists(path) && pl_delete(path)) return "The choice could not be saved.";
    if (sync_manifest(0)) { g_on = 0; return "The car's list could not be changed now. If the service is started with the car, it will do nothing."; }
  }
  g_on = on;
  return 0;
}

static void lasted(void *arg)
{
  char path[340];
  (void)arg;
  pl_sleep(g_opts.second * (LASTED_MS / 1000u));
  data_path(path, sizeof path, "boot-try");
  pl_delete(path);
}

/* 1: the service may do its work; 0: it was started by the unit and has to stay idle */
int boot_start(int by_unit)
{
  char path[340], n[4] = "1", *t;
  u32 tries = 0, i, last = 0;
  for (i = 0; g_app[i]; i++) if (g_app[i] == '\\') last = i;          /* ...\0x000000D5\app -> ...\0x000000D5\data */
  st_copy(g_data, last + 1 < sizeof g_data ? last + 1 : sizeof g_data, g_app);
  st_cat(g_data, sizeof g_data, "\\data");
  g_by_unit = by_unit;
  data_path(path, sizeof path, "start-with-car");
  g_on = pl_exists(path);
  data_path(path, sizeof path, "boot-try");
  t = pl_read_all(path, 0, 8);
  if (t) tries = t[0] >= '0' && t[0] <= '9' ? (u32)(t[0] - '0') : TRIES_MOST;
  pl_free(t);
  if (!by_unit) { sync_manifest(g_on); return 1; }     /* also after an update, whose manifest has no such line */
  if (g_on && tries >= TRIES_MOST) {
    pl_log("start with the car: the last %u starts did not last, so it is turned off", tries);
    boot_set(0);
    pl_delete(path);
    g_on = 0;
    return 0;
  }
  if (!g_on) { pl_log("started by the unit although starting with the car is off: nothing is done"); sync_manifest(0); return 0; }
  n[0] = (char)('1' + tries);
  if (pl_write_all(path, n, 1)) { pl_log("start with the car: no room for the safety mark, so nothing is done"); return 0; }
  pl_thread(lasted, 0);
  return 1;
}
