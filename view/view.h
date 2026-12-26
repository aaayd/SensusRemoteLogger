/* view.h - what the files of the view process share. The build gives APP_TITLE_W (the app's name), SERVICE_W (the service's file),
 * LOG_FOLDER_W (its folder among the shared logs) and ST_NAME_W; the sources are the same for RemoteLogger and TLS Test. */
#pragma once
#include <ihu/ihu.h>
#include "qt_min.h"

inline void *operator new(unsigned int, void *p) { return p; }

extern const QMetaObject *const qobject_meta_import __asm__("__imp_?staticMetaObject@QObject@@2UQMetaObject@@B");

/* shell.cpp */
class LogAppWindow;
LogAppWindow *shell_start(QQuickView *view);           /* before the QML is loaded */
void shell_qml_loaded(LogAppWindow *shell);            /* after it */

/* network.cpp */
bool permit_start();                                 /* false: the service cannot ask this view for the network */
void permit_stop();

/* stick_logs.cpp */
void logs_to_stick();                                /* the two logs, to a stick that has a folder "<app>-logs" */
DWORD helper(void *);                                /* thread: starts the service */
extern volatile int g_opened;                         /* 0 until the user has opened the app; the service is started each time this changes */
extern wchar_t g_base[260];                          /* the package folder, "\\HDD3\\Qt\\0x000000D5\\" */
