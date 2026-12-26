/* main.c - the start of the service, the same for RemoteLogger and for TLS Test.
 *
 * On the unit the screen starts it. On a PC it runs against a folder that stands in for the unit's drives:
 *   service --root <folder> [--port N] [--server https://localhost:N/files/] [--second ms] [--idle s] [--most bytes]
 *           [--patience ms] [--clock s] [--permit] [--by-unit]
 * --by-unit: as if the unit had started it. --permit asks a screen for the network as on the unit (tests/permit-test.cpp plays it). */
#include "app.h"
#include "net/net.h"

char g_app[300];
service_opts g_opts = { "", 1000, 3600, 100u * 1024u * 1024u, 60000 };

/* An update of the app is unpacked to \HDD7\Qt\<id> first. The unit cannot stop a service that it did not start, and a program that
 * runs cannot be replaced: so this one ends by itself as soon as that folder appears. */
static void until_update(void *arg)
{
  static const char UNPACKED[] = "\\HDD7\\Qt\\" ST_ID_TEXT;
  int before = pl_exists(UNPACKED);
  (void)arg;
  for (;; pl_sleep(100)) {
    int now = pl_exists(UNPACKED);
    if (now && !before) pl_exit();
    before = now;
  }
}

/* 1: it could not go on; 0: another one runs already, or the unit started this one and it is not wanted.
 * A service that the unit started must not end by itself, whatever comes back from here: the unit might restart. */
static int start(const char *root, const char *app_dir, u16 port, int permit, int by_unit)
{
  char path[340];
  int n;
  pl_init(root);
  st_copy(g_app, sizeof g_app, app_dir);
  if (by_unit && !boot_start(1)) return 0;             /* before the mutex: the screen can still start one that works */
  if (!pl_single_instance()) return 0;
  pl_detail = 1;
  pl_log_share(ST_APP, "service");
  pl_log(ST_APP " " ST_VERSION " starting in %s, by %s", g_app, by_unit ? "the unit" : "the screen");
  if (!by_unit) boot_start(0);
  st_fmt(path, sizeof path, "%s\\cacert.pem", g_app);
  n = http_load_roots(path);
  if (n > 0) pl_log("%d trusted certificate roots", n); else pl_log("no trusted certificate roots in %s", path);
  if (pl_net_init()) pl_log("no network");
  http_patience(g_opts.patience);
  permit_enable(permit);
  if (!by_unit) pl_thread(until_update, 0);            /* one that the unit started, the unit can stop */
  service_start();
  serve(port);
  return 1;
}

#ifdef ST_IHU
#include <ihu/ihu.h>
#include "../view/args.h"

int svc_qt_run(int *argc, char **argv);                /* view/svc_qt.cpp */
static char g_dir[300];

static DWORD run(void *arg)
{
  int by_unit = arg != 0;
  if (start(0, g_dir, ST_PORT, 1, by_unit) && !by_unit) pl_exit();
  return 0;
}

int ihu_main(void)
{
  static prog_args a;
  static wchar_t w[260];
  DWORD tid;
  HANDLE h;
  int n = (int)GetModuleFileNameW(0, w, 260), i;
  while (n > 0 && w[n - 1] != L'\\') n--;
  if (n > 0) n--;
  for (i = 0; i < n && i < (int)sizeof g_dir - 1; i++) g_dir[i] = w[i] < 128 ? (char)w[i] : '?';
  if (!g_dir[0]) st_copy(g_dir, sizeof g_dir, "\\HDD3\\Qt\\" ST_ID_TEXT "\\app");
  args_get(&a);
  if (a.argc >= 3 && (h = CreateThread(0, 0, run, &a, 0, &tid)) != 0) { CloseHandle(h); return svc_qt_run(&a.argc, a.argv); }      /* started by the unit: register with it */
  run(0);                                              /* started by the screen */
  return 0;
}
#else
int main(int argc, char **argv)
{
  const char *root = 0;
  u32 port = ST_PORT, v;
  int i, permit = 0, by_unit = 0;
  for (i = 1; i < argc; i++) if (st_eq(argv[i], "--permit")) permit = 1; else if (st_eq(argv[i], "--by-unit")) by_unit = 1;
  for (i = 1; i + 1 < argc; i++) {
    if (st_eq(argv[i], "--root")) root = argv[++i];
    else if (st_eq(argv[i], "--server")) g_opts.server = argv[++i];
    else if (st_eq(argv[i], "--port")) st_parse_u32(argv[++i], &port);
    else if (st_eq(argv[i], "--second")) st_parse_u32(argv[++i], &g_opts.second);
    else if (st_eq(argv[i], "--idle")) st_parse_u32(argv[++i], &g_opts.idle);
    else if (st_eq(argv[i], "--most")) st_parse_u32(argv[++i], &g_opts.most);
    else if (st_eq(argv[i], "--patience")) st_parse_u32(argv[++i], &g_opts.patience);
    else if (st_eq(argv[i], "--clock")) { i++; pl_test_clock = st_parse_u32(argv[i][0] == '-' ? argv[i] + 1 : argv[i], &v) ? (argv[i][0] == '-' ? -(int)v : (int)v) : 0; }
  }
  if (!root) return 2;
  return start(root, "\\HDD3\\Qt\\" ST_ID_TEXT "\\app", (u16)port, permit, by_unit) && !by_unit ? 0 : by_unit ? (pl_sleep(0x7fffffff), 1) : 1;
}
#endif
