/* tus.c - the requests of the resumable upload protocol tus 1.0.0, with creation and creation-defer-length */
#include "util/util.h"
#include "net/net.h"

static void b64(st_buf *b, const char *s)
{
  static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  u32 n = st_len(s), i;
  for (i = 0; i < n; i += 3) {
    u32 v = (u32)(u8)s[i] << 16 | (i + 1 < n ? (u32)(u8)s[i + 1] << 8 : 0) | (i + 2 < n ? (u32)(u8)s[i + 2] : 0);
    char q[4] = { T[v >> 18], T[v >> 12 & 63], i + 1 < n ? T[v >> 6 & 63] : '=', i + 2 < n ? T[v & 63] : '=' };
    sb_add(b, q, 4);
  }
}

int tus_url_ok(const char *url)
{
  const char *o = http_origin();
  u32 n = st_len(o);
  if (!st_istarts(url, o) || url[n] != '/') return 0;
  for (; *url; url++) if ((u8)*url <= ' ' || (u8)*url >= 127) return 0;
  return 1;
}

static const char *path_of(const char *url) { return url + st_len(http_origin()); }

void tus_options(http_res *res) { http_request("OPTIONS", http_base_path(), 0, 0, 0, res); }

void tus_create(const char *app, const char *file, u32 base, http_res *res)
{
  st_buf h, name;
  char t[12], loc[600];
  sb_init(&h); sb_init(&name);
  sb_str(&name, app); sb_str(&name, "/"); sb_str(&name, file);
  st_fmt(t, sizeof t, "%u", base);
  sb_str(&h, "Upload-Defer-Length: 1\r\nUpload-Metadata: filename "); b64(&h, name.p ? name.p : "");
  sb_str(&h, ",app "); b64(&h, app);
  sb_str(&h, ",base "); b64(&h, t);
  sb_str(&h, "\r\n");
  if (h.failed || name.failed) { memset(res, 0, sizeof *res); res->trouble = NET_MEMORY; st_copy(res->why, sizeof res->why, "out of memory"); }
  else http_request("POST", http_base_path(), h.p, 0, 0, res);
  sb_free(&h); sb_free(&name);
  if (res->status != 201) return;
  if (res->location[0] == '/' && res->location[1] != '/') {
    st_copy(loc, sizeof loc, http_origin()); st_cat(loc, sizeof loc, res->location);
    st_copy(res->location, sizeof res->location, loc);
  }
  if (!tus_url_ok(res->location)) {                   /* the token must not go anywhere else */
    res->status = 0; res->trouble = NET_ANSWER;
    st_copy(res->why, sizeof res->why, "the server gave no usable address for the upload");
  }
}

void tus_head(const char *url, http_res *res) { http_request("HEAD", path_of(url), 0, 0, 0, res); }

void tus_patch(const char *url, u32 offset, const void *data, u32 n, int last, http_res *res)
{
  char h[160];
  int at = st_fmt(h, sizeof h, "Content-Type: application/offset+octet-stream\r\nUpload-Offset: %u\r\n", offset);
  if (last) st_fmt(h + at, (u32)(sizeof h - (u32)at), "Upload-Length: %u\r\n", offset + n);
  http_request("PATCH", path_of(url), h, data, n, res);
}
