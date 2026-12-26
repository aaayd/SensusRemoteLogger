/* net.h - getting online: the network permit, HTTPS, the server's upload protocol */
#pragma once
#include "util/util.h"

/* ---- the network permit, asked of the view (permit.c) --------------------- */
void permit_enable(int on);
int permit_on(void);
int permit_acquire(const char *host, char *why, u32 whycap);   /* 0: connect now */
void permit_release(void);
int permit_view(void);                                /* the screen is running (always so on a PC) */

/* ---- HTTPS (http.c) --------------------------------------------------------
 * One server, one connection, kept open from one request to the next. TLS 1.2 only; the certificate is always checked.
 * The one exception is a server in the user's own home network, given by its address (192.168.1.20): plain HTTP, never anywhere else.
 * Redirects are not followed: the token goes to this server and to no other. */

/* what went wrong when no answer came */
enum { NET_OK, NET_NAME, NET_ROUTE, NET_BLOCKED, NET_SILENT, NET_LOST, NET_CLOCK, NET_CERT, NET_TLS, NET_ANSWER, NET_MEMORY };

typedef struct {
  u32 status;                                         /* 0: there was no answer, see trouble */
  int trouble;
  char why[200];                                      /* the technical reason, for the log */
  int has_offset, has_length, deferred;
  u32 offset, length;                                 /* Upload-Offset, Upload-Length */
  u32 retry_after;                                    /* seconds, 0: not said */
  char location[600];
} http_res;

int http_load_roots(const char *pem_path);            /* number of trusted roots, <=0 on failure */
int http_server(const char *url);                     /* "https://host[:port]/path/", or "http://" and a home address; 0 if it is not one */
int http_plain(void);                                 /* the server is one at home, without encryption; it may do without a token */
const char *http_server_text(char *out, u32 cap, const char *in);   /* what somebody typed -> the whole address; 0, or what is wrong */
int http_server_shipped(char *out, u32 cap);          /* the one in the package, if its owner put one there; 0: done */
const char *http_origin(void);                        /* "https://host[:port]" */
const char *http_base_path(void);                     /* "/path/" */
const char *http_host(void);
u16 http_port(void);
void http_token(const char *token);                   /* sent with every request; "" for none. Never logged */
void http_patience(u32 request_ms);                   /* how long one request may take, 60 s unless said */
void http_stop_when(int (*stopped)(void));            /* everything ends soon once this says so */
int http_stopped(void);
int http_open(http_res *res);                         /* 0: connected and the certificate is good */
void http_request(const char *method, const char *path, const char *headers, const void *body, u32 n, http_res *res);
void http_close(void);
void http_tls_text(char *out, u32 cap);               /* "TLS 1.2, cipher 0xc02b" */
int clock_wrong(void);                                /* the unit's clock cannot be right */

/* ---- resumable uploads, tus 1.0.0 (tus.c) ---------------------------------- */
void tus_options(http_res *res);                      /* 200 or 204: the token is good */
void tus_create(const char *app, const char *file, u32 base, http_res *res);          /* 201, the address is in location */
void tus_head(const char *url, http_res *res);
void tus_patch(const char *url, u32 offset, const void *data, u32 n, int last, http_res *res);    /* last: this ends the upload */
int tus_url_ok(const char *url);                      /* an address on our server */
