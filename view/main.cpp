/* main.cpp - the view process. From Homebrew (SPAppstore), trimmed; the same for RemoteLogger and TLS Test.
 *
 * QtArbiter starts this when the app's tile is opened. It
 *   0. opens its log,
 *   1. registers with the unit under the ID on its command line (args.h),
 *      and starts the service (stick_logs.cpp),
 *   2. shows qml\main.qml with the unit's own Qt 5.1,
 *   3. answers the HMI (shell.cpp) and the service's requests for the network (network.cpp). */
#include "view.h"
#include "args.h"
#include "../ihu/applog.h"

void operator delete(void *) noexcept {}                 /* nothing here is ever freed */
void operator delete(void *, unsigned int) noexcept {}

static QString qs(const wchar_t *s) { return QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s)); }

/* Qt's own warnings, QML errors among them, go to the log too */
static void on_qt_message(QtMsgType type, const QMessageLogContext &, const QString &text)
{
  ihu_log(L"[qt %d] %s", (int)type, (const wchar_t *)text.utf16());
}

extern "C" int ihu_main(void)
{
  static prog_args args;
  wchar_t dir[260], path[320];
  int n = (int)GetModuleFileNameW(0, dir, 260);
  while (n > 0 && dir[n - 1] != L'\\') n--;
  dir[n] = 0;                                              /* "\HDD3\Qt\0x000000D5\app\" */

  wchar_t base[260];                                       /* the package folder: dir without "app\" */
  int b = n - 1;
  while (b > 0 && dir[b - 1] != L'\\') b--;
  for (int i = 0; i < b; i++) base[i] = dir[i];
  base[b] = 0;
  wsprintfW(path, L"%sdata", base);
  CreateDirectoryW(path, 0);
  wsprintfW(path, L"%sdata\\view.log", base);
  {                                                        /* the app's own copy of the log begins anew when it is long */
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW(path, &fd);
    if (f != INVALID_HANDLE_VALUE) { FindClose(f); if (fd.nFileSizeLow > 256u * 1024u) DeleteFileW(path); }
  }
  ihu_log_to_file(path);
  applog_start(L"\\HDD3", LOG_FOLDER_W, L"view");   /* and to the folder all apps share */
  ihu_log_also = applog_write;
  for (int i = 0; i <= b; i++) g_base[i] = base[i];
  args_get(&args);
  ihu_log(L"[view] view build " ST_BUILD_W L" (version %d) starting in %s with %d arguments: %s", ST_VERSION_CODE, dir, args.argc - 1, ihu_cmdline ? ihu_cmdline : L"(none)");
  logs_to_stick();                                         /* before anything that can go wrong */
  DWORD tid;
  HANDLE th = CreateThread(0, 0, helper, 0, 0, &tid);
  if (th) CloseHandle(th);

  wchar_t qdir[300];
  wsprintfW(qdir, L"%sqml", dir);
  wsprintfW(path, L"%s\\main.qml", qdir);
  if (!ihu_file_exists(path)) { ihu_log(L"[view] %s is missing", path); return 2; }
  ihu_log(L"[view] QML: %s", path);

  /* Qt objects live for the whole process: allocated generously, never freed */
  qInstallMessageHandler(on_qt_message);
  new (ihu_alloc(1024)) QGuiApplication(args.argc, args.argv, 0x050100);
  QQuickView *view = new (ihu_alloc(1024)) QQuickView(0);
  ihu_log(L"[view] Qt is up");
  view->setResizeMode(QQuickView::SizeRootObjectToView);
  {                                                        /* the whole screen, see-through, as the unit composes apps */
    QSurfaceFormat f = view->window()->requestedFormat();
    f.setSamples(8);
    view->window()->setFormat(f);
    view->window()->resize(768, 1024);
    view->quickWindow()->setColor(QColor(Qt::transparent));
    view->quickWindow()->setClearBeforeRendering(true);
  }
  view->engine()->addImportPath(qs(qdir));

  LogAppWindow *shell = shell_start(view);
  bool permits = permit_start();                           /* before the QML asks the service for anything */
  view->setSource(QUrl::fromLocalFile(qs(path)));
  if (!view->rootObject()) {                               /* this unit's Qt lacks something it uses: never just a black tile */
    ihu_log(L"[view] main.qml cannot be loaded (see above): the plain screen instead");
    wsprintfW(path, L"%s\\Rescue.qml", qdir);
    view->setSource(QUrl::fromLocalFile(qs(path)));
  }
  shell_qml_loaded(shell);
  ihu_log(L"[view] entering the event loop");
  int rc = QGuiApplication::exec();
  if (permits) permit_stop();
  ihu_log(L"[view] exit %d", rc);
  return rc;
}
