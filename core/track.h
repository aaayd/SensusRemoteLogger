/* track.h - the logs that are known, and how far each of them is uploaded.
 *
 * Only the sender's thread changes any of this, and only while it holds pl_lock; so it may read without the lock,
 * and every other thread has to take it. */
#pragma once
#include "app.h"

#define DRIVE "\\HDD3"
#define LOGS "\\HDD3\\homebrew\\logs"
#define OWN "\\HDD3\\homebrew\\" ST_APP                /* settings, token, state */
#define USB "USB-stick"                                /* the name of the sticks among the apps, here and on the server */
#define HEAD_MOST 256u                                 /* a log is known by these first bytes and the time it was made */

typedef struct app_t {
  struct app_t *next;
  char *name;
  int on, present;                                    /* present: its folder was there at the last look */
  int usb;                                            /* not an app: the USB sticks. present: one is plugged in */
  u32 files, last_ok;                                 /* logs in it; unix time of its last upload */
} app_t;

typedef struct log_t {
  struct log_t *next;
  app_t *app;
  char *name;                                         /* the file's name now: it may be renamed. On a stick: UH1\Weather-logs\view.log */
  pl_time made;
  u32 hlen; char hash[65];                            /* SHA-256 of its first hlen bytes */
  char *url;                                          /* the upload, 0: none yet */
  u32 base, sent;                                     /* where in the file the upload began; how much of it the server has */
  u32 size, changed;                                  /* as last seen; unix time of the last change */
  u8 finished;                                        /* the upload is ended; the file may still grow */
  u8 closing;                                         /* the file is gone: only the upload is left to be ended */
  u8 foreign;                                         /* the upload was begun with another token */
  /* not saved */
  u8 verify;                                          /* ask the server how much it has before anything is sent */
  u8 seen, stale;                                     /* stale: not what it was, wait for the next look */
  u32 missing, looked, hold, last, turn;              /* ticks; hold: not before then. turn: when it was served */
  u32 lsize; pl_time written;                         /* as the folder lists it */
  u32 conflicts, odd, shrunk;                         /* shrunk: when it was first seen shorter than before (sticks) */
} log_t;

extern app_t *g_apps;
extern log_t *g_logs;
extern app_t *g_last_app;                             /* the one served last */
extern int g_dirty;                                   /* something is not saved yet */

char *dup_text(const char *s);
app_t *app_get(const char *name);                     /* made if it is not there; 0: no memory */
void log_free(log_t *r);                              /* also takes it out of the list */

/* store.c. 0: done; -1: the drive does not let it */
int state_load(void);
int state_save(void);
int settings_save(void);
int token_load(char token[17]);
int token_save(const char *token);
void token_forget(void);
void server_load(char *url, u32 cap);                 /* "": none is set */
int server_save(const char *url);

/* scan.c */
void scan_sticks(void);                               /* the logs that the apps have put on USB sticks */
int dump_logs_to_stick(u32 *copied, char *err, u32 errcap); /* copies all detected app logs to a USB stick */
int scan(void);                                       /* looks at all folders; 0: complete */
int log_read(log_t *r, u8 *buf, u32 n);               /* the next n bytes to be sent; how many, or -1: it is not the same file any more */
int log_idle(log_t *r);                               /* finished by its app: long unchanged, and there is a newer one */
void log_path(char *out, u32 cap, const char *app, const char *file);
