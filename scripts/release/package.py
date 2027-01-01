#!/usr/bin/env python3
"""把编译好的 cerdr、Qt 和用到的库放进一个文件夹，压缩成 tar.gz，解开就能运行。

用法：package.py <构建目录> <Qt 的目录，例如 …/6.11.3/gcc_64> <放到哪里>
需要 patchelf 和 binutils。内容和原因见 docs/mod-design.md 第 9 节“发布的文件”。

  bin/      cerdr、cerdr-server、cerdr-window
  share/    自带的 mod、layout 等
  runtime/  Qt 和其它的库，目录的划分与 Qt 安装时相同，Qt 由此找到自己的插件
  licenses/ install.sh  cerdr.desktop  cerdr.svg  README.txt
"""
import fnmatch
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent.parent
PROGRAMS = ("cerdr", "cerdr-server", "cerdr-window")

# 运行时才载入的插件，从依赖关系中看不出来。没有写的不带：gtk3 会带进一整套 GTK，数据库和打印用不到
PLUGINS = ("platforms/libqxcb.so", "platforms/libqwayland*.so", "platforms/libqoffscreen.so", "wayland-*/*.so", "xcbglintegrations/*.so",
           "platforminputcontexts/*.so", "platformthemes/libqxdgdesktopportal.so", "iconengines/*.so",
           *(f"imageformats/libq{name}.so" for name in ("gif", "ico", "jpeg", "svg", "pdf", "webp")),
           "networkinformation/libqnetworkmanager.so", "tls/*.so")
# 浏览器内核自己的文字，cerdr 只有中文和英文的界面。其它语言的系统使用英文
LOCALES = ("en-US", "en-GB", "zh-CN", "zh-TW")

# 系统里的库：有的要与显卡驱动、声音和桌面一致，不能用别处编译的；NSS 有自己的插件，还要跟着系统修补漏洞
SYSTEM = ("libc.so.*", "libm.so.*", "libdl.so.*", "librt.so.*", "libpthread.so.*", "libresolv.so.*", "libutil.so.*", "ld-linux*", "libstdc++.so.*", "libgcc_s.so.*",
          "libGL.so.*", "libGLX.so.*", "libOpenGL.so.*", "libEGL.so.*", "libgbm.so.*", "libdrm.so.*", "libX11.so.*", "libX11-xcb.so.*", "libxcb.so.*",
          "libwayland-*.so.*", "libfontconfig.so.*", "libfreetype.so.*", "libexpat.so.*", "libz.so.*", "libasound.so.*", "libdbus-1.so.*", "libudev.so.*",
          "libglib-2.0.so.*", "libgobject-2.0.so.*", "libgio-2.0.so.*", "libgthread-2.0.so.*", "libnss3.so", "libnssutil3.so", "libsmime3.so", "libnspr4.so", "libplc4.so", "libplds4.so", "libgssapi_krb5.so.*")
# 有的系统默认没有安装，或者版本不同，一起带上
CARRIED = ("libuv.so.*", "libxcb-*.so.*", "libxkbcommon.so.*", "libxkbcommon-x11.so.*", "libxkbfile.so.*", "libXcomposite.so.*", "libXdamage.so.*", "libXext.so.*",
           "libXfixes.so.*", "libXrandr.so.*", "libXrender.so.*", "libXtst.so.*", "libXi.so.*", "libXau.so.*", "libXdmcp.so.*", "libbsd.so.*", "libmd.so.*",
           "libbrotlicommon.so.*", "libbrotlidec.so.*", "libzstd.so.*")


def run(*args):
    return subprocess.run([str(a) for a in args], check=True, capture_output=True, text=True).stdout


def like(name, patterns):
    return any(fnmatch.fnmatch(name, p) for p in patterns)


def needed(path):
    return re.findall(r"\(NEEDED\).*\[(.*)\]", run("readelf", "-d", path))


def is_program(path):
    if path.is_symlink() or not path.is_file():
        return False
    with open(path, "rb") as f:
        return f.read(4) == b"\x7fELF"


def qml_modules(qt):
    """mod 可以使用的模块，WebPage 用到的，以及它们又用到的。返回各个目录"""
    names = [line for line in (SOURCE / "scripts/qt-modules.txt").read_text("utf-8").split("\n") if line and not line.startswith("#")]
    with tempfile.TemporaryDirectory() as folder:
        everything = Path(folder) / "Everything.qml"
        everything.write_text("".join(f"import {n}\n" for n in [*names, "QtWebEngine", "QtWebChannel"]) + "Item {}\n")
        found = json.loads(run(qt / "libexec/qmlimportscanner", "-qmlFiles", everything, "-importPath", qt / "qml"))
    have = {m["name"]: m["relativePath"] for m in found if m.get("relativePath")}
    if missing := [n for n in names if n not in have]:
        sys.exit(f"Qt 中没有这些 QML 模块：{' '.join(missing)}")
    return sorted(set(have.values()))


def copy(source, to):
    to.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, to)  # 是链接时复制它指向的文件


def copy_qt(qt, to):
    for pattern in PLUGINS:
        found = [p for p in (qt / "plugins").glob(pattern) if not p.name.endswith(".debug")]
        if not found:
            sys.exit(f"Qt 中没有插件 {pattern}")
        for p in found:
            copy(p, to / "plugins" / p.relative_to(qt / "plugins"))
    for module in qml_modules(qt):
        for p in (qt / "qml" / module).iterdir():  # 里面的目录是别的模块，或者只在设计时使用，用到的都在列表里
            if p.is_file() and not p.name.endswith((".debug", ".qmltypes")):
                copy(p, to / "qml" / module / p.name)
        for inner in ("images", "icons", "shaders", "resources"):
            if (qt / "qml" / module / inner).is_dir():
                shutil.copytree(qt / "qml" / module / inner, to / "qml" / module / inner, dirs_exist_ok=True)
    copy(qt / "libexec/QtWebEngineProcess", to / "libexec/QtWebEngineProcess")
    for p in (qt / "resources").iterdir():
        if p.is_file() and ".debug." not in p.name and "devtools" not in p.name:
            copy(p, to / "resources" / p.name)
    for name in LOCALES:
        copy(qt / f"translations/qtwebengine_locales/{name}.pak", to / f"translations/qtwebengine_locales/{name}.pak")


def system_libraries():
    """名称和位置。只要 64 位的"""
    return {m[1]: m[2] for m in re.finditer(r"^\s*(\S+) \(.*x86-64.*\) => (\S+)$", run("/sbin/ldconfig", "-p"), re.M)}


def copy_libraries(qt, root):
    """从已经放好的程序和插件出发，把需要的库逐个放进来"""
    lib, system = root / "runtime/lib", system_libraries()
    todo, seen, unknown, used = [p for p in root.rglob("*") if is_program(p)], set(), {}, set()
    while todo:
        user = todo.pop()
        for name in needed(user):
            if name in seen:
                continue
            seen.add(name)
            if (qt / "lib" / name).exists():
                copy(qt / "lib" / name, lib / name)
            elif like(name, CARRIED):
                if name not in system:
                    sys.exit(f"{user.name} 需要 {name}，这里没有安装")
                copy(system[name], lib / name)
                run("patchelf", "--set-rpath", "$ORIGIN", lib / name)  # 让它找到一起带上的，不用系统里的
            elif like(name, SYSTEM):
                used.add(name)
                continue
            else:
                unknown[name] = user.name
                continue
            todo.append(lib / name)
    if unknown:
        sys.exit("没有决定要不要带上这些库，请写进 CARRIED 或者 SYSTEM：\n" + "\n".join(f"  {n}（{u} 需要）" for n, u in sorted(unknown.items())))
    return used


def newest_glibc(root):
    found = {tuple(map(int, v.split("."))) for p in root.rglob("*") if is_program(p) for v in re.findall(r"GLIBC_(\d+\.\d+)", run("objdump", "-T", p))}
    return ".".join(map(str, max(found)))


def copy_licenses(to):
    shutil.copytree(HERE / "licenses", to)
    shutil.copy(SOURCE / "LICENSE", to / "cerdr.txt")
    shutil.copy(SOURCE / "third_party/nlohmann/LICENSE.MIT", to / "nlohmann-json.txt")
    shutil.copy(SOURCE / "third_party/ghostty/LICENSE", to / "libghostty-vt.txt")
    for p in (SOURCE / "third_party/web").glob("*.LICENSE.txt"):
        shutil.copy(p, to / p.name.replace(".LICENSE", ""))


def main():
    build, qt, out = (Path(a).resolve() for a in sys.argv[1:4])
    version = re.search(r"project\(cerdr VERSION (\S+)", (SOURCE / "CMakeLists.txt").read_text("utf-8"))[1]
    root = out / f"cerdr-{version}-linux-x86_64"
    if root.exists():
        shutil.rmtree(root)
    for name in PROGRAMS:
        copy(build / "bin" / name, root / "bin" / name)
        run("strip", root / "bin" / name)
        run("patchelf", "--set-rpath", "$ORIGIN/../runtime/lib", root / "bin" / name)
    shutil.copytree(build / "share/cerdr", root / "share/cerdr")
    copy_qt(qt, root / "runtime")
    used = copy_libraries(qt, root)
    copy_licenses(root / "licenses")
    for name in ("install.sh", "cerdr.desktop", "cerdr.svg", "README.txt"):
        shutil.copy2(HERE / name, root / name)

    packed = out / (root.name + ".tar.gz")
    run("tar", "-C", out, "--sort=name", "--owner=0", "--group=0", "--numeric-owner", "-czf", packed, root.name)
    digest = hashlib.sha256(packed.read_bytes()).hexdigest()
    (out / (packed.name + ".sha256")).write_text(f"{digest}  {packed.name}\n")
    size = sum(p.stat().st_size for p in root.rglob("*") if p.is_file())
    print(f"{packed}\n解开前 {packed.stat().st_size / 1e6:.0f} MB，解开后 {size / 1e6:.0f} MB，需要 glibc {newest_glibc(root)}")
    print("使用系统中的库：" + " ".join(sorted(used)))


main()
