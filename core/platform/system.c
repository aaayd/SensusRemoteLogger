/* system.c - start-up, memory, threads, the log, the clock and randomness. */
#include "util/util.h"
#include "platform/platform.h"
#include "platform/win.h"
#include "../../ihu/applog.h"

static wchar_t g_root[MAX_PATH];
static HANDLE g_mutex;
static HANDLE g_logmutex;

#ifndef ST_IHU
/* tests: a file "HDD3-gone" in the root folder plays a drive that is not there */
static int test_drive_gone(void)
{
  wchar_t w[MAX_PATH + 16];
  u32 n = 0, i = 0;
  while (g_root[n]) { w[n] = g_root[n]; n++; }
  do w[n++] = L"\\HDD3-gone"[i]; while (L"\\HDD3-gone"[i++]);
  return GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
}
#endif

/* device path (UTF-8) -> wide path, under the root folder when testing on a PC */
int wpath(const char *p, wchar_t *out, u32 cap)
{
  u32 n = 0;
  int m;
#ifndef ST_IHU
  if (g_root[0] && st_starts(p, "\\HDD3") && test_drive_gone()) p = "\\no such drive\\x";
#endif
  while (g_root[n]) { if (n + 1 >= cap) return 0; out[n] = g_root[n]; n++; }
  m = MultiByteToWideChar(CP_UTF8, 0, p, -1, out + n, (int)(cap - n));
  if (m <= 0) { out[0] = 0; return 0; }
  return 1;
}

void pl_init(const char *root)
{
  g_root[0] = 0;
  if (root && *root) MultiByteToWideChar(CP_UTF8, 0, root, -1, g_root, MAX_PATH - 1);
  g_mutex = CreateMutexW(0, FALSE, 0);
  g_logmutex = CreateMutexW(0, FALSE, 0);
}

void *pl_alloc(u32 n) { return LocalAlloc(LMEM_ZEROINIT, n ? n : 1); }
void pl_free(void *p) { if (p) LocalFree(p); }
u32 pl_ticks(void) { return GetTickCount(); }
void pl_sleep(u32 ms) { Sleep(ms); }
void pl_lock(void) { WaitForSingleObject(g_mutex, INFINITE); }
void pl_unlock(void) { ReleaseMutex(g_mutex); }

/* a named block of memory both programs of the app see, zeroed when first made; 0 on failure */
void *pl_shared(const wchar_t *name, u32 size)
{
  HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, size, name);
  return h ? MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, size) : 0;
}

int pl_single_instance(void)
{
  wchar_t name[MAX_PATH + 32] = ST_NAME_W L"Service";
  HANDLE h;
  u32 n = 0, i;
  while (name[n]) n++;
  for (i = 0; g_root[i]; i++) name[n++] = g_root[i] == L'\\' ? L'/' : g_root[i];   /* on a PC: one for each stand-in unit */
  name[n] = 0;
  h = CreateMutexW(0, FALSE, name);
  if (h && GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(h); return 0; }   /* not ours: do not keep it alive */
  return 1;
}

/* ---- threads ------------------------------------------------------------------ */

typedef struct { void (*fn)(void *); void *arg; } thread_start;

static DWORD ST_THREADCALL thread_tramp(void *p)
{
  thread_start t = *(thread_start *)p;
  pl_free(p);
  t.fn(t.arg);
  return 0;
}

int pl_thread(void (*fn)(void *), void *arg)
{
  thread_start *t = pl_alloc(sizeof *t);
  DWORD tid;
  HANDLE h;
  if (!t) return -1;
  t->fn = fn; t->arg = arg;
  h = CreateThread(0, 0, thread_tramp, t, 0, &tid);
  if (!h) { pl_free(t); return -1; }
  CloseHandle(h);
  return 0;
}

/* ---- log -------------------------------------------------------------------- */

int pl_detail;

int pl_log_share(const char *app, const char *program)
{
  static wchar_t drive[MAX_PATH * 2], a[40], p[40];
  if (applog.lock) return 1;
  if (!wpath("\\HDD3", drive, MAX_PATH * 2)) return 0;
  if (MultiByteToWideChar(CP_UTF8, 0, app, -1, a, 40) <= 0 || MultiByteToWideChar(CP_UTF8, 0, program, -1, p, 40) <= 0) return 0;
  applog_start(drive, a, p);
  return applog.lock != 0;
}

static void log_line(const char *fmt, __builtin_va_list ap)
{
  char line[600];
  wchar_t wl[600];
  int n, i;
  n = st_fmt(line, 16, "[%u] ", pl_ticks() / 1000u);
  n += st_vfmt(line + n, (u32)(sizeof line - 3 - (u32)n), fmt, ap);
  if (n > (int)sizeof line - 3) n = (int)sizeof line - 3;
  line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
  for (i = 0; i <= n; i++) wl[i] = (u8)line[i] < 128 ? (wchar_t)line[i] : L'?';
  WaitForSingleObject(g_logmutex, INFINITE);
  OutputDebugStringW(wl);
#ifndef ST_IHU
  { DWORD put; WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line, (DWORD)n, &put, 0); }
#endif
  applog_write(line, (unsigned)n);
  ReleaseMutex(g_logmutex);
}

void pl_log(const char *fmt, ...)
{
  __builtin_va_list ap;
  __builtin_va_start(ap, fmt);
  log_line(fmt, ap);
  __builtin_va_end(ap);
}

void pl_trace(const char *fmt, ...)
{
  __builtin_va_list ap;
  if (!pl_detail) return;
  __builtin_va_start(ap, fmt);
  log_line(fmt, ap);
  __builtin_va_end(ap);
}

/* ---- this program and its threads --------------------------------------------- */

#ifdef ST_IHU
void pl_exit(void) { TerminateProcess((HANDLE)66, 0); }     /* 66 and 65: CE's handles for the process and the thread itself */

void pl_quiet_thread(void)
{
  typedef BOOL (*setfn)(HANDLE, int);
  HANDLE m = LoadLibraryW(L"coredll.dll");
  setfn set = m ? (setfn)GetProcAddressW(m, L"SetThreadPriority") : 0;
  int ok = set ? set((HANDLE)65, 4) & 0xff : 0;             /* 4 is THREAD_PRIORITY_BELOW_NORMAL on CE */
  pl_log("low priority: %s", ok ? "yes" : "not possible");
}
#else
int pl_test_clock;
void pl_exit(void) { ExitProcess(0); }
void pl_quiet_thread(void) { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
#endif

/* ---- time and randomness ------------------------------------------------------ */

void pl_now(u32 *days, u32 *seconds)
{
  SYSTEMTIME t;
  int y, m, era;
  u32 yoe, doy, doe;
  memset(&t, 0, sizeof t);
  GetSystemTime((void *)&t);
  /* days from civil (H. Hinnant), then shifted to "days since 1 January, year 0" */
  y = t.wYear; m = t.wMonth;
  if (m <= 2) y--;
  era = y / 400;
  yoe = (u32)(y - era * 400);
  doy = (153u * (u32)(m > 2 ? m - 3 : m + 9) + 2u) / 5u + t.wDay - 1u;
  doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  *days = (u32)era * 146097u + doe + 60u;   /* +60: 1 Mar year 0 is day 60 of year 0 */
  *seconds = t.wHour * 3600u + t.wMinute * 60u + t.wSecond;
}

u32 pl_unix(void)
{
  u32 days, secs;
  pl_now(&days, &secs);
#ifndef ST_IHU
  secs += (u32)pl_test_clock;
#endif
  return (days - 719528u) * 86400u + secs;      /* 1 January 1970 is day 719528 */
}

/* t / 10,000,000 - 11,644,473,600 bit by bit: there is no 64-bit division on the unit */
u32 pl_time_unix(pl_time t)
{
  u32 rest = 0, qhi = 0, qlo = 0;
  int i;
  for (i = 63; i >= 0; i--) {
    rest = (rest << 1) | ((i >= 32 ? t.hi >> (i - 32) : t.lo >> i) & 1u);
    qhi = (qhi << 1) | (qlo >> 31);
    qlo <<= 1;
    if (rest >= 10000000u) { rest -= 10000000u; qlo |= 1u; }
  }
  /* 11,644,473,600 = 2 * 2^32 + 3,054,539,008 */
  if (qhi < 2 || (qhi == 2 && qlo < 3054539008u)) return 0;
  if (qhi > 3 || (qhi == 3 && qlo >= 3054539008u)) return 0xFFFFFFFFu;
  return qlo - 3054539008u;
}

void pl_random(u8 *buf, u32 n)
{
  static u32 mix = 0x9E3779B9u;
  u32 i;
  memset(buf, 0, n);
  {
#ifdef ST_IHU
    typedef BOOL (*genfn)(DWORD, BYTE *);
    HANDLE m = LoadLibraryW(L"coredll.dll");
    genfn fn = m ? (genfn)GetProcAddressW(m, L"CeGenRandom") : 0;
    if (fn) fn(n, buf);
#else
    typedef BOOLEAN (WINAPI *genfn)(void *, ULONG);
    HMODULE m = LoadLibraryW(L"advapi32.dll");
    genfn fn = m ? (genfn)(void *)GetProcAddress(m, "SystemFunction036") : 0;
    if (fn) fn(buf, n);
#endif
  }
  /* stir in the clock and addresses as well, in case the system source is missing */
  for (i = 0; i < n; i++) {
    mix ^= GetTickCount() + (u32)(size_t)&i + i;
    mix ^= mix << 13; mix ^= mix >> 17; mix ^= mix << 5;
    buf[i] ^= (u8)(mix >> 11);
  }
}
