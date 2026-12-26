/* files.c - files and folders. */
#include "util/util.h"
#include "platform/platform.h"
#include "platform/win.h"

pl_file pl_open(const char *path, int write)
{
  wchar_t w[MAX_PATH * 2];
  HANDLE h;
  if (!wpath(path, w, MAX_PATH * 2)) return 0;
  h = CreateFileW(w, write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ, 0,
                  write ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  return h == INVALID_HANDLE_VALUE ? 0 : (pl_file)h;
}

int pl_read(pl_file f, void *buf, u32 n)
{
  DWORD got = 0;
  if (!ReadFile((HANDLE)f, buf, n, &got, 0)) return -1;
  return (int)got;
}

int pl_write(pl_file f, const void *buf, u32 n)
{
  DWORD put = 0;
  if (!n) return 0;
  return (WriteFile((HANDLE)f, buf, n, &put, 0) && put == n) ? 0 : -1;
}

int pl_seek(pl_file f, u32 pos)
{
  return SetFilePointer((HANDLE)f, (LONG)pos, 0, FILE_BEGIN) == 0xFFFFFFFFu ? -1 : 0;
}

u32 pl_size(pl_file f)
{
  DWORD hi = 0, lo = GetFileSize((HANDLE)f, &hi);
  return (hi || lo == 0xFFFFFFFFu) ? 0xFFFFFFFFu : lo;
}

void pl_close(pl_file f) { if (f) CloseHandle((HANDLE)f); }

static DWORD attrs(const char *path)
{
  wchar_t w[MAX_PATH * 2];
  if (!wpath(path, w, MAX_PATH * 2)) return INVALID_FILE_ATTRIBUTES;
  return GetFileAttributesW(w);
}

int pl_exists(const char *path) { return attrs(path) != INVALID_FILE_ATTRIBUTES; }

int pl_isdir(const char *path)
{
  DWORD a = attrs(path);
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

int pl_mkdirs(const char *path)
{
  char part[400];
  wchar_t w[MAX_PATH * 2];
  u32 i, n = st_len(path);
  if (n >= sizeof part) return -1;
  for (i = 1; i <= n; i++) {
    if (path[i] != '\\' && path[i] != 0) continue;
    memcpy(part, path, i);
    part[i] = 0;
    if (wpath(part, w, MAX_PATH * 2)) CreateDirectoryW(w, 0);   /* fails for parts that exist */
  }
  return pl_isdir(path) ? 0 : -1;
}

int pl_delete(const char *path)
{
  wchar_t w[MAX_PATH * 2];
  if (!wpath(path, w, MAX_PATH * 2)) return -1;
  return DeleteFileW(w) ? 0 : -1;
}

int pl_rename(const char *from, const char *to)
{
  wchar_t a[MAX_PATH * 2], b[MAX_PATH * 2];
  if (!wpath(from, a, MAX_PATH * 2) || !wpath(to, b, MAX_PATH * 2)) return -1;
  return MoveFileW(a, b) ? 0 : -1;
}

static int entry(const WIN32_FIND_DATAW *fd, char *name, u32 cap, pl_entry *e)
{
  if (WideCharToMultiByte(CP_UTF8, 0, fd->cFileName, -1, name, (int)cap, 0, 0) <= 0) return 0;
  e->name = name;
  e->isdir = (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  e->size = fd->nFileSizeHigh ? 0xFFFFFFFFu : fd->nFileSizeLow;
#ifdef ST_IHU
  e->made.lo = fd->ftCreationTime.lo; e->made.hi = fd->ftCreationTime.hi;
  e->written.lo = fd->ftLastWriteTime.lo; e->written.hi = fd->ftLastWriteTime.hi;
#else
  e->made.lo = fd->ftCreationTime.dwLowDateTime; e->made.hi = fd->ftCreationTime.dwHighDateTime;
  e->written.lo = fd->ftLastWriteTime.dwLowDateTime; e->written.hi = fd->ftLastWriteTime.dwHighDateTime;
#endif
  return 1;
}

/* 0: that is all there is; -1: the folder could not be read to its end, so nothing may be concluded from what is missing.
 * An empty folder has no "." on Windows CE and is reported as "nothing found". */
static int list(const char *dir, const char *which, pl_list_fn fn, void *ctx)
{
  static char pat[800], name[800];                    /* only the thread that watches the logs lists folders */
  static wchar_t w[MAX_PATH * 2];
  static WIN32_FIND_DATAW fd;
  pl_entry e;
  HANDLE h;
  DWORD why;
  st_fmt(pat, sizeof pat, "%s\\%s", dir, which);
  if (!wpath(pat, w, MAX_PATH * 2)) return -1;
  h = FindFirstFileW(w, &fd);
  if (h == INVALID_HANDLE_VALUE) {
    why = GetLastError();
    return (why == 2 || why == 18) && pl_isdir(dir) ? 0 : -1;
  }
  do {
    if (fd.cFileName[0] == L'.' && (!fd.cFileName[1] || (fd.cFileName[1] == L'.' && !fd.cFileName[2]))) continue;
    if (entry(&fd, name, sizeof name, &e)) fn(ctx, &e);
  } while (FindNextFileW(h, &fd));
  why = GetLastError();
  FindClose(h);
  return why == 18 || pl_isdir(dir) ? 0 : -1;          /* 18: ERROR_NO_MORE_FILES */
}

int pl_list(const char *dir, pl_list_fn fn, void *ctx) { return list(dir, "*", fn, ctx); }
void pl_list_sticks(pl_list_fn fn, void *ctx) { list("", "UH*", fn, ctx); }      /* USB sticks are the folders \UH1, \UH7... while they are plugged in */

/* what a listing says about one file; 0 ok. e->name is not set */
int pl_stat(const char *path, pl_entry *e)
{
  static wchar_t w[MAX_PATH * 2];                     /* the same thread as pl_list */
  static WIN32_FIND_DATAW fd;
  static char name[800];
  HANDLE h;
  if (!wpath(path, w, MAX_PATH * 2)) return -1;
  h = FindFirstFileW(w, &fd);
  if (h == INVALID_HANDLE_VALUE) return -1;
  FindClose(h);
  if (!entry(&fd, name, sizeof name, e)) return -1;
  e->name = 0;
  return 0;
}

/* Another app's log: to read only, and that app may go on writing. Close it soon: while it is open it cannot be renamed. */
pl_file pl_open_log(const char *path)
{
  static wchar_t w[MAX_PATH * 2];
  HANDLE h;
  if (!wpath(path, w, MAX_PATH * 2)) return 0;
  h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  return h == INVALID_HANDLE_VALUE ? 0 : (pl_file)h;
}

void *pl_read_all(const char *path, u32 *size, u32 max)
{
  pl_file f = pl_open(path, 0);
  u32 n;
  u8 *b;
  if (!f) return 0;
  n = pl_size(f);
  if (n > max) { pl_close(f); return 0; }
  b = pl_alloc(n + 2);
  if (b && pl_read(f, b, n) != (int)n) { pl_free(b); b = 0; }
  pl_close(f);
  if (b && size) *size = n;
  return b;
}

/* writes a file and makes sure that it is on the disk; 0 ok */
int pl_write_new(const char *path, const void *data, u32 n)
{
  pl_file f = pl_open(path, 1);
  int rc;
  if (!f) return -1;
  rc = pl_write(f, data, n);
  if (!FlushFileBuffers((HANDLE)f)) rc = -1;
  pl_close(f);
  if (rc) pl_delete(path);
  return rc;
}

/* writes to a temporary name first so a power cut cannot leave half a file; who reads it also looks for the .tmp */
int pl_write_all(const char *path, const void *data, u32 n)
{
  char tmp[400];
  st_fmt(tmp, sizeof tmp, "%s.tmp", path);
  if (pl_write_new(tmp, data, n)) return -1;
  pl_delete(path);
  return pl_rename(tmp, path);
}
