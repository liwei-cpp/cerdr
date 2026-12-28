"""读取和保存文本文件的测试。用法见 protocol_lab.py。"""
import os, stat, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import CLEANUP, MACHINE, main


class Place:
    """一个临时目录，以及对其中文件的请求"""

    def __init__(self, client):
        self.c, self.folder = client, tempfile.mkdtemp(prefix="cerdr-test-")
        CLEANUP.append(self.folder)

    def path(self, name):
        return f"{self.folder}/{name}"

    def put(self, name, content):
        with open(self.path(name), "wb") as f:
            f.write(content if isinstance(content, bytes) else content.encode())

    def content(self, name):
        with open(self.path(name), "rb") as f:
            return f.read()

    def read(self, name):
        return self.c.req("file.read", machine=MACHINE, path=self.path(name))

    def write(self, name, text, version=""):
        return self.c.req("file.write", machine=MACHINE, path=self.path(name), text=text, version=version)


def test_round_trip(new):
    """读到的内容原样写回，不改变换行符和末尾的换行。开头的 BOM 不算内容，保存时还在"""
    p = Place(new())
    for text in ("", "a\n", "没有换行", "a\r\nb\r\n", "混合\r\n换行\n", "\u2028 😀 \x7f\t\x1b[0m\n"):
        p.put("a.txt", text)
        got = p.read("a.txt")
        assert got["text"] == text and got["writable"] is True, (text, got)
        after = p.write("a.txt", text + "加一行\n", got["version"])
        assert p.content("a.txt") == (text + "加一行\n").encode(), text
        assert p.read("a.txt")["version"] == after["version"] != got["version"]
    p.put("bom.txt", "\ufeff有标记\n")
    got = p.read("bom.txt")
    assert got["text"] == "有标记\n", got
    after = p.write("bom.txt", "改了\n", got["version"])
    assert p.content("bom.txt") == "\ufeff改了\n".encode() and p.read("bom.txt")["version"] == after["version"]
    big = "中文和 ascii\n" * 200000
    p.put("big.txt", big)
    got = p.read("big.txt")
    assert got["text"] == big
    p.write("big.txt", big + "x", got["version"])
    assert p.content("big.txt") == (big + "x").encode()


def test_unreadable(new):
    p = Place(new())
    p.put("image", b"\x89PNG\r\n\x1a\n\0\0")
    p.put("latin", b"caf\xe9\n")
    for name, bad in (("cut", b"a\xe4\xb8"), ("long", b"\xc0\xaf"), ("long3", b"\xe0\x80\xaf"), ("half", b"\xed\xa0\x80"), ("over", b"\xf4\x90\x80\x80")):
        p.put(name, bad)
        assert p.read(name)["code"] == "not_text", name
    os.mkdir(p.path("folder"))
    os.mkfifo(p.path("pipe"))  # 读取它会一直等待
    p.put("huge", b"a" * (5 * 2**20 + 1))
    p.put("secret", "x")
    os.chmod(p.path("secret"), 0)
    codes = {name: p.read(name)["code"] for name in ("image", "latin", "folder", "pipe", "huge", "none", "image/below", "secret")}
    assert codes == {"image": "not_text", "latin": "not_text", "folder": "not_text", "pipe": "not_text", "huge": "too_big",
                     "none": "no_file", "image/below": "no_file", "secret": "failed"}, codes
    assert p.c.req("file.read", machine=MACHINE, path="a.txt")["code"] == "bad_request"
    p.put("limit", b"a" * (5 * 2**20))
    assert len(p.read("limit")["text"]) == 5 * 2**20


def test_changed_meanwhile(new):
    """内容已经不是读取时的，就不写入"""
    p = Place(new())
    p.put("a.txt", "1\n")
    version = p.read("a.txt")["version"]
    p.put("a.txt", "别人写的\n")
    refused = p.write("a.txt", "我写的\n", version)
    assert refused["code"] == "changed" and p.content("a.txt").decode() == "别人写的\n", refused
    # 只有时间变了，或者又改回来，都不算
    p.put("a.txt", "1\n")
    version = p.write("a.txt", "2\n", version)["version"]
    # 用户决定覆盖：先得到现在的版本
    p.put("a.txt", "又是别人写的\n")
    p.write("a.txt", "我写的\n", p.read("a.txt")["version"])
    assert p.content("a.txt").decode() == "我写的\n"
    os.remove(p.path("a.txt"))
    assert p.write("a.txt", "3\n", version)["code"] == "gone" and not os.path.exists(p.path("a.txt"))
    # 没有版本表示新建，已经有了就不写入
    assert "version" in p.write("a.txt", "3\n") and p.content("a.txt") == b"3\n"
    assert p.write("a.txt", "4\n")["code"] == "changed" and p.content("a.txt") == b"3\n"
    assert "version" in p.write("new/below/b.txt", "b")


def test_keeps_attributes(new):
    """保存以后，文件的权限、链接和别的名字不变，旁边不留下别的文件"""
    p = Place(new())
    save = lambda name, text: p.write(name, text, p.read(name)["version"])
    p.put("run.sh", "#!/bin/sh\n")
    os.chmod(p.path("run.sh"), 0o750)
    save("run.sh", "#!/bin/sh\nls\n")
    assert stat.S_IMODE(os.stat(p.path("run.sh")).st_mode) == 0o750
    os.symlink("run.sh", p.path("link"))
    save("link", "从链接\n")
    assert os.path.islink(p.path("link")) and p.content("run.sh").decode() == "从链接\n"
    p.put("one", "1")
    os.link(p.path("one"), p.path("two"))
    save("one", "一")
    assert p.content("two").decode() == "一"
    save("one", "")
    assert p.content("two") == b""
    p.put("note", "1")
    try:
        os.setxattr(p.path("note"), "user.mark", b"x")
        save("note", "2")
        assert os.getxattr(p.path("note"), "user.mark") == b"x" and p.content("note") == b"2"
    except OSError:
        pass  # 这个文件系统不支持
    # 不能在旁边建立文件时直接写入；不能写的文件说明原因
    os.mkdir(p.path("closed"))
    p.put("closed/a", "长的内容\n")
    os.chmod(p.path("closed"), 0o500)
    save("closed/a", "短\n")
    assert p.content("closed/a").decode() == "短\n"
    os.chmod(p.path("closed"), 0o700)
    os.chmod(p.path("run.sh"), 0o400)
    got = p.read("run.sh")
    assert got["writable"] is False and p.write("run.sh", "x", got["version"])["code"] == "failed"
    assert p.content("run.sh").decode() == "从链接\n"
    assert set(os.listdir(p.folder)) == {"run.sh", "link", "one", "two", "note", "closed"}, os.listdir(p.folder)


def test_kinds(new):
    """路径是文件还是目录；不存在、管道和相对路径都不算"""
    p = Place(new())
    p.put("文件", "x")
    os.mkdir(p.path("folder"))
    os.mkfifo(p.path("pipe"))
    os.symlink(p.path("folder"), p.path("link"))
    os.symlink(p.path("none"), p.path("broken"))
    names = ["文件", "folder", "folder/", "link", "none", "broken", "pipe", "文件/below"]
    ask = lambda paths: p.c.req("file.kinds", machine=MACHINE, paths=paths)
    got = ask([p.path(n) for n in names] + ["文件", "", "/"])
    assert got["kinds"] == ["file", "folder", "folder", "folder", "", "", "", "", "", "", "folder"], got
    assert ask([])["kinds"] == []
    for bad in ("x", [1], None):
        assert ask(bad)["code"] == "bad_request", bad


def test_stamps(new):
    """文件有任何变化时随之变化，没有变化时不变；不存在时为空"""
    p = Place(new())
    p.put("a", "x")
    ask = lambda *names: p.c.req("file.stamps", machine=MACHINE, paths=[p.path(n) for n in names])["stamps"]
    first, none = ask("a", "none")
    assert first and none == "" and ask("a") == [first]
    seen = {first}

    def changed(why):
        [now] = ask("a")
        assert now and now not in seen, why
        seen.add(now)
    p.put("a", "y")
    changed("大小相同")
    os.utime(p.path("a"), (1, 1))
    p.put("b", "z")
    os.utime(p.path("b"), (1, 1))
    changed("时间")
    os.replace(p.path("b"), p.path("a"))
    changed("换成另一个文件，大小和修改时间都相同")
    os.chmod(p.path("a"), 0o400)
    changed("权限")
    os.remove(p.path("a"))
    assert ask("a") == [""]
    assert p.c.req("file.stamps", machine=MACHINE, paths=["a", ""])["stamps"] == ["", ""]
    for bad in ("x", [1], None):
        assert p.c.req("file.stamps", machine=MACHINE, paths=bad)["code"] == "bad_request", bad


main(globals())
