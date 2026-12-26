#!/usr/bin/env python3
"""Build RemoteLogger for the Sensus head unit.

  python build.py package          build/pkg: the app folder as it sits on the unit
  python build.py car <XX>         build/car: RemoteLogger as a VBF for a USB stick
  python build.py host             the service as a Windows program, to try it on a PC

  --mine with package or car: the server's address of private.conf goes into the package, so that it need not be typed. For your
  own car only: the folder is then called ...-mine. Without --mine no package has a server in it; everybody enters the own one.

XX are two version letters that no VBF with part number 31667039 had before on that car, whichever app it was; never AA or AB.
Needs Python 3.9 or later and `pip install ziglang` (zig is the compiler, linker and archiver)."""
import glob
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.join(HERE, "ihu", "openihu")
OUT = os.path.join(HERE, "build")
BR = os.path.join(HERE, "third_party", "bearssl")
BR_SRC = sorted(glob.glob(os.path.join(BR, "src", "**", "*.c"), recursive=True))
BR_INC = ["-I", os.path.join(BR, "inc"), "-I", os.path.join(BR, "src")]
SHARED = [os.path.join(HERE, "core", f) for f in ("main.c", "serve.c")] + sorted(f for d in ("net", "platform", "util") for f in glob.glob(os.path.join(HERE, "core", d, "*.c")))
HEADERS = [f for d in ("core", "ihu", "view") for f in glob.glob(os.path.join(HERE, d, "**", "*.h"), recursive=True)]
INC = ["-I", os.path.join(HERE, "core")]
WARN = ["-Wall", "-Wextra", "-Wno-missing-field-initializers", "-Wframe-larger-than=3900"]
VIEW = [os.path.join(HERE, "view", f) for f in ("main.cpp", "shell.cpp", "network.cpp", "stick_logs.cpp")]

sys.path.insert(0, os.path.join(HERE, "ihu"))
import manifest  # noqa: E402
import toolchain  # noqa: E402


class App:
    """a program: its settings, its own sources, its folders"""

    def __init__(self, key, conf, sources, qml, assets):
        self.key, self.conf_path, self.sources, self.qml, self.assets = key, os.path.join(HERE, conf), [os.path.join(HERE, s) for s in sources], os.path.join(HERE, qml), os.path.join(HERE, assets)
        self.conf = manifest.read_conf(self.conf_path)
        self.id = int(self.conf["PackageID"], 0)
        self.service = self.conf["Service"]
        self.pkg = os.path.join(OUT, "pkg" if key == "logger" else key + "-pkg")
        self.host = os.path.join(OUT, "host", self.service)

    def flags(self):
        c = self.conf
        name = os.path.splitext(c["ViewProcess"])[0]
        return ['-DST_VERSION="%s"' % c["VersionName"], "-DST_VERSION_CODE=%s" % c["Version"], '-DST_BUILD_W=L"%s"' % c["VersionName"], '-DST_APP="%s"' % c["LogFolder"], '-DST_NAME_W=L"%s"' % name,
                "-DST_ID=0x%X" % self.id, '-DST_ID_TEXT="0x%08X"' % self.id, "-DST_PORT=%s" % c["Port"], '-DST_SERVICE="%s"' % self.service,
                '-DAPP_TITLE_W=L"%s"' % c["ApplicationName"], '-DSERVICE_W=L"%s"' % self.service, '-DLOG_FOLDER_W=L"%s"' % c["LogFolder"], "-ffile-prefix-map=%s=." % HERE]


PRIVATE = os.path.join(HERE, "private.conf")               # Server = https://...  of the owner of this folder; not part of the project
LOGGER = App("logger", "app.conf", ["core/sender.c", "core/scan.c", "core/store.c", "core/boot.c"], "qml", "assets")
TLSTEST = App("tlstest", "tlstest/app.conf", ["tlstest/main.c"], "tlstest/qml", "tlstest/assets") if os.path.isdir(os.path.join(HERE, "tlstest")) else None      # a small test program, not in the repository
APPS = [a for a in (LOGGER, TLSTEST) if a]
CONFS = [a.conf_path for a in APPS]


def compile_all(cc, opts, srcs, objdir, label, also=()):
    """compiles what is newer than its object; returns the objects"""
    os.makedirs(objdir, exist_ok=True)
    newest = max(os.path.getmtime(f) for f in list(also) + [toolchain.__file__])
    todo, objs, failed = [], [], []
    for src in srcs:
        obj = os.path.join(objdir, os.path.basename(os.path.dirname(src)) + "-" + os.path.splitext(os.path.basename(src))[0] + ".o")
        objs.append(obj)
        if not os.path.isfile(obj) or max(newest, os.path.getmtime(src)) > os.path.getmtime(obj):
            todo.append((src, obj))
    if todo:
        print("compiling %d file(s) for %s" % (len(todo), label), flush=True)

    def one(job):
        r = subprocess.run(cc + opts + ["-c", "-o", job[1], job[0]], capture_output=True, text=True)
        if r.returncode:
            failed.append(os.path.basename(job[0]) + "\n" + r.stderr.strip())
        elif r.stderr.strip():
            print(r.stderr.strip())
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        list(pool.map(one, todo))
    if failed:
        sys.exit("FAILED:\n" + "\n".join(failed))
    return objs


def host():
    out = os.path.join(OUT, "host")
    cc, cpu = toolchain.zig("cc"), "-mcpu=baseline"          # for any PC, not only the one it is built on
    br = compile_all(cc, [cpu, "-O2", "-w"] + BR_INC, BR_SRC, os.path.join(out, "bearssl"), "the PC (BearSSL)")
    for a in APPS:
        objs = compile_all(cc, [cpu, "-O2", "-g"] + WARN + INC + BR_INC + a.flags(), SHARED + a.sources, os.path.join(out, a.key), "the PC (%s)" % a.key, HEADERS + CONFS)
        toolchain.run_rsp(cc, [cpu, "-o", a.host] + objs + br + ["-lws2_32"], os.path.join(out, a.key))
        if os.path.isfile(os.path.join(HERE, "tests", "permit-test.cpp")):
          subprocess.check_call(toolchain.zig("c++") + [cpu, "-O1", "-Wall", "-o", os.path.join(out, a.key + "-permit-test.exe"), '-DST_NAME_W=L"%s"' % os.path.splitext(a.conf["ViewProcess"])[0],
                                                       os.path.join(HERE, "tests", "permit-test.cpp")])
        print("built", a.host)


def ihu(app):
    out = os.path.join(OUT, "ihu")
    tc = toolchain.Ihu(SDK, out)
    tc.imports("coredll", [os.path.join(SDK, "spec", "coredll.spec"), os.path.join(HERE, "ihu", "coredll_app.spec")])
    tc.imports("ws2", [os.path.join(HERE, "ihu", "ws2.spec")], prelude='#include "ihu_ws2_types.h"')
    tc.cxx_imports("qt", os.path.join(HERE, "view", "qt.imports"))
    tc.cxx_imports("qtcore", os.path.join(HERE, "view", "qtcore.imports"))
    br_flags = ["-DBR_USE_WIN32_RAND=0", "-DBR_USE_WIN32_TIME=0", "-DBR_USE_UNIX_TIME=0", "-DBR_USE_URANDOM=0", "-DBR_USE_GETENTROPY=0",
                "-DBR_LE_UNALIGNED=0", "-DBR_BE_UNALIGNED=0", "-I", os.path.join(HERE, "ihu", "libc")] + BR_INC
    br = compile_all(tc.cc, tc.cflags + ["-w"] + br_flags, BR_SRC, os.path.join(out, "bearssl"), "the IHU (BearSSL)")
    also, own = HEADERS + CONFS, os.path.join(out, app.key)
    objs = compile_all(tc.cc, tc.cflags + INC + br_flags + WARN + ["-DST_IHU", "-I", os.path.join(HERE, "ihu")] + app.flags(), SHARED + app.sources, own, "the IHU (%s)" % app.key, also)
    cxx = tc.cflags + tc.cxxflags + ["-Wall", "-I", os.path.join(HERE, "view")] + app.flags()
    objs += compile_all(tc.cxx, cxx, [os.path.join(HERE, "view", "svc_qt.cpp")], own, "the IHU (service registration)", also)
    svc = tc.link(app.service, objs + br, ["coredll", "ws2", "qtcore"])
    view = tc.link(app.conf["ViewProcess"], compile_all(tc.cxx, cxx, VIEW, own, "the IHU (view)", also), ["coredll", "qt"])
    return svc, view


def private_server():
    return manifest.read_conf(PRIVATE).get("Server", "") if os.path.isfile(PRIVATE) else ""


def package(app, mine=False):
    svc, view = ihu(app)
    pkg = app.pkg + ("-mine" if mine else "")
    shutil.rmtree(pkg, ignore_errors=True)
    shutil.copytree(LOGGER.qml, os.path.join(pkg, "qml"))
    if app.qml != LOGGER.qml:                                 # TLS Test has its own App.qml and uses the other pieces of RemoteLogger
        shutil.copytree(app.qml, os.path.join(pkg, "qml"), dirs_exist_ok=True)
    for f in glob.glob(os.path.join(app.assets, "*.png")) + [os.path.join(HERE, "content", "cacert.pem"), svc, view, os.path.join(HERE, "LICENSE.md"), os.path.join(HERE, "THIRD-PARTY.md")]:
        shutil.copy(f, pkg)
    shutil.copytree(os.path.join(HERE, "licenses"), os.path.join(pkg, "licenses"))
    manifest.write_manifest(app.conf, os.path.join(pkg, "ManifestFile.ini"))
    server = private_server()
    if mine:
        if not server:
            sys.exit("--mine needs a private.conf with a line: Server = https://...")
        open(os.path.join(pkg, "server.txt"), "w", newline="").write(server)
    elif server:                                              # nobody else gets to see it: not even by a mistake in the source
        host = re.sub("^https://", "", server).split("/")[0].encode()
        for r, _, fs in os.walk(pkg):
            for f in fs:
                if re.search(re.escape(host) + b"|" + re.escape(host.decode().encode("utf-16-le")), open(os.path.join(r, f), "rb").read(), re.I):
                    sys.exit("PRIVATE: %s has the server's address in it" % f)
    size = sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(pkg) for f in fs)
    print("package folder %s (%d kB)" % (pkg, size // 1024))
    return pkg


def car(app, letters, mine=False):
    if not re.fullmatch("[A-Z]{2}", letters) or letters in ("AA", "AB"):
        sys.exit("the version letters are two capitals, not AA or AB")
    pkg, out = package(app, mine), os.path.join(OUT, ("car" if app is LOGGER else "car-" + app.key) + ("-mine" if mine else ""))
    lzss = os.path.join(OUT, "lzss.exe" if os.name == "nt" else "lzss")
    subprocess.check_call(toolchain.zig("cc") + ["-O2", "-w", "-o", lzss, os.path.join(HERE, "tools", "lzss.c")])
    shutil.rmtree(out, ignore_errors=True)
    subprocess.check_call([sys.executable, os.path.join(HERE, "tools", "deploy-vbf.py"), "pack", pkg, out, "--lzss", lzss, "--sw-version", letters, "--app-version", app.conf["VersionName"]])


if __name__ == "__main__":
    mine = "--mine" in sys.argv
    sys.argv = [a for a in sys.argv if a != "--mine"]
    cmd = sys.argv[1] if len(sys.argv) > 1 else "all"
    if cmd == "host": host()
    elif cmd == "package": [package(a, mine) for a in APPS]
    elif cmd in ("car", "tlstest") and len(sys.argv) == 3 and (cmd == "car" or TLSTEST): car(LOGGER if cmd == "car" else TLSTEST, sys.argv[2], mine)
    elif cmd == "all": host(); [package(a) for a in APPS]
    else: sys.exit(__doc__)
