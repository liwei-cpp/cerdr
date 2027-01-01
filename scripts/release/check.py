#!/usr/bin/env python3
"""解开发布的文件，真的打开窗口，检查终端、自带的 Qt 模块、图片和网页都能用，并保存画面。

用法：check.py <cerdr-….tar.gz> <画面保存成什么，例如 window.png>
显示在哪里由 DISPLAY、WAYLAND_DISPLAY 和 QT_QPA_PLATFORM 决定。设置、状态和 ~ 都在临时目录里，不影响用户的。
"""
import base64
import json
import os
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import time
from pathlib import Path

SOURCE = Path(__file__).resolve().parent.parent.parent
QT = (200, 0, 120)     # 引用了全部 Qt 模块的 mod 画的
IMAGE = (0, 90, 200)   # 下面这张 WebP 图片的颜色，读取它的是 Qt 单独的一个模块
PAGE = (0, 160, 80)    # 网页中载入了显示 Markdown 的部分以后画的

MOD = """
%s
import Cerdr

Panel {
    title: "check"
    Component.onCompleted: Cerdr.workspaces.create({ folder: %s })
    Rectangle { width: parent.width / 2; height: parent.height; color: "#c80078" }
    Image { width: parent.width / 2; height: parent.height / 2; source: "picture.webp" }
    WebPage {
        id: web
        x: parent.width / 2
        width: parent.width / 2
        height: parent.height
        page: Qt.resolvedUrl("page.html")
    }
    Timer {
        interval: web.ready ? 1500 : 25000  // 网页一直没有准备好时也截下来，看看是什么样子
        running: true
        onTriggered: {
            if (!web.ready) console.warn("the page is not ready")
            if (!parent.Window.window.contentItem.grabToImage(r => { r.saveToFile(%s); r.saveToFile(%s) })) console.warn("no picture")
        }
    }
}
"""
HTML = """<!DOCTYPE html>
<body style="margin: 0; background: #888">
<script src="qrc:///qtwebchannel/qwebchannel.js"></script>
<script src="qrc:///cerdr/markdown.js"></script>
<script>
if (typeof MarkdownView === "function") document.body.style.background = "rgb(0, 160, 80)"
new QWebChannel(qt.webChannelTransport, c => c.objects.cerdr.ready())
</script>
"""
WEBP = "UklGRmwAAABXRUJQVlA4TF8AAAAvD8ADAHdAkG3TWd5f5BphIG2b/ty/sJvK/Mc+ABTLKIgC5wHTatuqHBKdRqaRiddF7kxB9TaEZpvV7gRmq805vuwAEf2vgmJeEFz79HLjhiCfHfeePG64a6VHx/1WPAA="
LAYOUT = {"title": "check",
          "window": {"row": [{"function": "workspace.list", "size": 200}, {"content": True}, {"mod": "release-check", "size": 400}]},
          "workspace": {"row": [{"function": "terminal.open", "open": True}]}}


def colors(ppm):
    """画面中每种颜色有多少像素"""
    kind, size, top, pixels = ppm.read_bytes().split(b"\n", 3)
    assert (kind, top) == (b"P6", b"255"), (kind, top)
    count = {}
    for i in range(0, len(pixels), 3):
        c = tuple(pixels[i:i + 3])
        count[c] = count.get(c, 0) + 1
    return size.decode(), count


def about(count, wanted):
    return sum(n for c, n in count.items() if all(abs(a - b) < 6 for a, b in zip(c, wanted)))


def running_from(folder):
    found = []
    for p in Path("/proc").glob("[0-9]*"):
        try:
            if os.readlink(p / "exe").startswith(str(folder)):
                found.append(int(p.name))
        except OSError:
            pass
    return found


def sandbox_of(folder):
    """网页的进程有没有在沙盒里：限制了系统调用（seccomp 为 2），并且有自己的用户命名空间，看不见别的进程和文件。
    不能按 --type=renderer 找，有的系统里进程的参数一直是启动时的"""
    found, limited, alone, hidden = 0, 0, 0, 0
    for p in Path("/proc").glob("[0-9]*"):
        try:
            words = (p / "cmdline").read_bytes()
            if b"QtWebEngineProcess" not in words or str(folder).encode() not in words:
                continue
            status = (p / "status").read_text()
        except OSError:
            continue
        found += 1
        limited += "\nSeccomp:\t2" in status
        try:
            alone += os.readlink(p / "ns/user") != os.readlink("/proc/self/ns/user")
        except OSError:
            hidden += 1
    return f"{found} 个进程，{limited} 个限制了系统调用，{alone} 个有自己的命名空间" + (f"，{hidden} 个不让查看" if hidden else "")


def main():
    base = Path(tempfile.mkdtemp(prefix="cerdr 检查-"))  # 空格和汉字都不应有影响
    home, picture, ppm = base / "home", Path(sys.argv[2]).resolve(), base / "window.ppm"
    with tarfile.open(sys.argv[1]) as t:
        t.extractall(base, filter="data")
    root = next(base.glob("cerdr-*"))
    config, project = home / ".config/cerdr", home / "project"
    mod = config / "mods/release-check"
    for folder in (mod, config / "layouts", project, base / "run"):
        folder.mkdir(parents=True)
    (base / "run").chmod(0o700)
    modules = [line for line in (SOURCE / "scripts/qt-modules.txt").read_text("utf-8").split("\n") if line and not line.startswith("#")]
    (mod / "mod.json").write_text(json.dumps({"id": "release-check", "title": "check", "main": "Main.qml", "area": "right", "scope": "window"}))
    (mod / "Main.qml").write_text(MOD % ("\n".join(f"import {m}" for m in modules), *(json.dumps(str(p), ensure_ascii=False) for p in (project, ppm, picture))), "utf-8")
    (mod / "page.html").write_text(HTML, "utf-8")
    (mod / "picture.webp").write_bytes(base64.b64decode(WEBP))
    (config / "layouts/check.json").write_text(json.dumps(LAYOUT))
    (config / "settings.json").write_text(json.dumps({"layout": "check", "sounds": False}))
    (home / ".bashrc").write_text("echo the terminal works\n")

    env = {k: v for k, v in os.environ.items() if not k.startswith(("CERDR_", "XDG_", "LD_", "QML", "CLAUDE"))}
    env |= {"HOME": str(home), "XDG_RUNTIME_DIR": str(base / "run"), "SHELL": "/bin/bash", "QT_FORCE_STDERR_LOGGING": "1"}
    if os.getuid() == 0:
        env["QTWEBENGINE_DISABLE_SANDBOX"] = "1"  # 浏览器内核不能以 root 运行沙盒，容器里只有 root
    cerdr, log = root / "bin/cerdr", open(base / "log.txt", "w+")
    problems = []
    window = subprocess.Popen([cerdr], cwd=project, env=env, stdout=log, stderr=log, start_new_session=True)
    try:
        end = time.time() + 45
        while time.time() < end and window.poll() is None and not (ppm.exists() and picture.exists()):
            time.sleep(0.2)
        time.sleep(0.5)
        if window.poll() is not None:
            problems.append(f"窗口自己结束了，退出码 {window.returncode}")
        elif not ppm.exists():
            problems.append("45 秒后还没有画面")
        else:
            size, count = colors(ppm)
            qt, image, page, whole = about(count, QT), about(count, IMAGE), about(count, PAGE), sum(count.values())
            print(f"画面 {size}，Qt 模块 {qt / whole:.0%}，图片 {image / whole:.0%}，网页 {page / whole:.0%}")
            if os.getuid() != 0:
                print("网页的沙盒：" + sandbox_of(root))
            if qt < whole * 0.05:
                problems.append("引用了全部 Qt 模块的 mod 没有画出来")
            if image < whole * 0.05:
                problems.append("WebP 图片没有画出来")
            if page < whole * 0.05:
                problems.append("网页没有画出来")
        listed = subprocess.run([cerdr, "ls"], env=env, capture_output=True, text=True).stdout
        screen = subprocess.run([cerdr, "read", "local/t1"], env=env, capture_output=True, text=True).stdout
        if "the terminal works" not in screen:
            problems.append(f"终端里没有应有的文字：{listed!r} {screen!r}")
    finally:
        if window.poll() is None:
            os.killpg(window.pid, signal.SIGTERM)
            window.wait(20)
        subprocess.run([cerdr, "stop"], env=env, capture_output=True)
        time.sleep(1)
        for pid in running_from(root):
            problems.append(f"没有结束：{pid}")
            os.kill(pid, signal.SIGKILL)
    log.seek(0)
    said = log.read()
    if "is not installed" in said or "Cannot load library" in said.replace("Cannot load library vulkan", ""):  # 没有 Vulkan 时用 OpenGL
        problems.append("缺少模块或者库，见输出")
    print("窗口的输出：\n" + said if said else "窗口没有输出")
    shutil.rmtree(base, ignore_errors=True)
    for p in problems:
        print("问题：" + p)
    sys.exit(1 if problems else 0)


main()
