/* app.h - what the parts of the service share. The build gives the names (build.py, app.conf):
 * ST_APP "RemoteLogger", ST_NAME_W the same as wide text, ST_ID 0xD5, ST_ID_TEXT "0x000000D5", ST_PORT, ST_VERSION. */
#pragma once
#include "util/util.h"
#include "platform/platform.h"

typedef struct {
  const char *server;                                 /* tests: where the logs go; "": as set in the app */
  u32 second;                                         /* tests: how many milliseconds a second of waiting takes; 1000 */
  u32 idle;                                           /* seconds without a change after which a log counts as finished; 3600 */
  u32 most;                                           /* bytes in one upload; 100 MB */
  u32 patience;                                       /* ms for one request; 60000 */
} service_opts;

extern char g_app[300];                               /* the app's folder, without a \ at the end */
extern service_opts g_opts;

/* ---- what main.c and serve.c need of a program: sender.c, or tlstest/main.c --------- */
int boot_start(int by_unit);                          /* boot.c, or tlstest/main.c. 0: started by the unit and not wanted, stay idle */
void service_start(void);                             /* starts its own threads and returns */
int service_get(const char *path, const char *q, st_buf *b);                 /* 1: b holds the answer */
const char *service_post(const char *path, const char *q, int *known);       /* 0: done, or why not */

/* boot.c: "Start with the car" */
int boot_on(void);
int boot_by_unit(void);                               /* this service was started by the unit, not by the screen */
const char *boot_set(int on);                         /* 0: done, or why not */

int query(const char *q, const char *key, char *out, u32 cap);    /* the value of one parameter, decoded; 0 if it is not there */
int serve(u16 port);
int token_sound(char *t);                             /* trims it, makes it lower case; 1: 16 letters a to z */
