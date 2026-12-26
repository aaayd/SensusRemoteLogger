/* platform.h - what the service needs of the system it runs on */
#pragma once
#include "util/util.h"

/* Paths are UTF-8 with backslashes, as on the unit ("\\HDD3\\Qt\\..."). On a PC
 * the platform layer puts them under the --root folder. */
void pl_init(const char *root);
void *pl_alloc(u32 n);                                /* zeroed; NULL on failure */
void pl_free(void *p);
u32 pl_ticks(void);
void pl_sleep(u32 ms);
int pl_log_share(const char *app, const char *program);    /* starts the log in the folder all apps share (ihu/applog.h); 1: it is on. Can be called again */
void pl_log(const char *fmt, ...);
extern int pl_detail;                                 /* 1: pl_trace writes too */
void pl_trace(const char *fmt, ...);                  /* what happens at every connection: this log is uploaded itself, so writing that each time would never end */
void pl_quiet_thread(void);                           /* the calling thread gives way to all others */
void pl_exit(void);                                   /* ends this program */
void pl_now(u32 *days, u32 *seconds);                 /* days since 1 Jan year 0, seconds in the day (UTC) */
u32 pl_unix(void);                                    /* seconds since 1970, UTC */
void pl_random(u8 *buf, u32 n);

typedef void *pl_file;
pl_file pl_open(const char *path, int write);         /* write: create or truncate */
int pl_read(pl_file f, void *buf, u32 n);             /* bytes read, -1 on error */
int pl_write(pl_file f, const void *buf, u32 n);      /* 0 ok, -1 error */
int pl_seek(pl_file f, u32 pos);
u32 pl_size(pl_file f);
void pl_close(pl_file f);
int pl_exists(const char *path);
int pl_isdir(const char *path);
int pl_mkdirs(const char *path);
int pl_delete(const char *path);
int pl_rename(const char *from, const char *to);
void *pl_read_all(const char *path, u32 *size, u32 max); /* terminated with a 0 byte */
int pl_write_new(const char *path, const void *data, u32 n);   /* written and flushed; 0 ok */
int pl_write_all(const char *path, const void *data, u32 n);   /* the same through <path>.tmp */
typedef struct { u32 lo, hi; } pl_time;               /* a file's time: 100 ns since 1601 */
typedef struct { const char *name; int isdir; u32 size; pl_time made, written; } pl_entry;      /* size 0xFFFFFFFF: 4 GB or more */
typedef void (*pl_list_fn)(void *ctx, const pl_entry *e);
void pl_list_sticks(pl_list_fn fn, void *ctx);         /* the folders of the USB sticks that are plugged in */
int pl_list(const char *dir, pl_list_fn fn, void *ctx);        /* 0: complete, -1: it is not */
int pl_stat(const char *path, pl_entry *e);           /* 0 ok */
pl_file pl_open_log(const char *path);                /* another app's file: read only, that app may go on writing */
u32 pl_time_unix(pl_time t);                          /* seconds since 1970; 0 if it is before */

int pl_net_init(void);
int pl_connect(const char *host, u16 port, u32 timeout_ms, int *code, char *why, u32 whycap);   /* socket or -1 with Winsock's number in *code; the
                                                       * timeout is for the name and for each address, all together get twice that */
void pl_net_stop(int (*stopped)(void));               /* pl_connect gives up when this says so; 0: never */
int pl_allow_out(u16 port);                           /* the firewall rules for going online: TCP to this port, and DNS; 0 takes them back. 0 ok */
int home_ip(const char *host);                        /* an address of a home network, such as 192.168.1.20 */
int pl_listen_loopback(u16 port);
int pl_accept(int ls, u32 timeout_ms);                /* socket, -1 error, -2 timeout */
int pl_send(int s, const void *buf, u32 n);           /* 0 ok, -1 error */
int pl_send_some(int s, const void *buf, u32 n, u32 timeout_ms);  /* bytes, -1 error, -2 timeout */
int pl_recv(int s, void *buf, u32 n, u32 timeout_ms); /* bytes, 0 closed, -1 error, -2 timeout */
void pl_closesock(int s);
int pl_thread(void (*fn)(void *), void *arg);
void pl_lock(void);
void pl_unlock(void);
void *pl_shared(const wchar_t *name, u32 size);
int pl_single_instance(void);                         /* 0 if another service already runs */
#ifndef ST_IHU
extern int pl_test_clock;                             /* tests: seconds added to the clock */
#endif
