"""读取和保存文本文件的测试。用法见 protocol_lab.py。"""
import base64, os, re, stat, subprocess, sys, tempfile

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


def test_remove(new):
    """内容还是读取时的才删除"""
    p = Place(new())
    remove = lambda name, version="": p.c.req("file.remove", machine=MACHINE, path=p.path(name), version=version)
    p.put("a.txt", "1\n")
    version = p.read("a.txt")["version"]
    p.put("a.txt", "别人写的\n")
    for given in (version, ""):
        assert remove("a.txt", given)["code"] == "changed" and p.content("a.txt").decode() == "别人写的\n"
    assert "code" not in remove("a.txt", p.read("a.txt")["version"]) and not os.path.exists(p.path("a.txt"))
    assert remove("a.txt", version)["code"] == "gone"
    assert "code" not in remove("a.txt"), "本来就没有"
    os.mkdir(p.path("folder"))
    assert remove("folder")["code"] == "not_text" and os.path.isdir(p.path("folder"))
    p.put("folder/b.txt", "b")
    assert "code" not in remove("folder/b.txt", p.read("folder/b.txt")["version"])
    assert os.listdir(p.path("folder")) == [], "用户的目录空了也留着"
    # mod 自己的目录空了就一起删除，还有别的东西时留着
    own = p.c.req("mod.folder", machine=MACHINE, mod="note", folder=p.folder)["folder"]
    write = lambda name: p.c.req("file.write", machine=MACHINE, path=f"{own}/{name}", text="x", version="")["version"]
    drop = lambda name, version: p.c.req("file.remove", machine=MACHINE, path=f"{own}/{name}", version=version)
    first, second = write("note.md"), write("images/a.txt")
    assert "code" not in drop("note.md", first) and os.listdir(own) == ["images"]
    assert "code" not in drop("images/a.txt", second) and not os.path.exists(own)
    assert os.path.isdir(os.path.dirname(own)), "只删除这个 worktree 的"
    assert p.c.req("file.remove", machine=MACHINE, path="a.txt", version="")["code"] == "bad_request"


def test_mod_folder(new):
    """mod 自己的文件放在哪里：每个 worktree 一个目录，与分支、从哪个子目录查看无关"""
    p = Place(new())
    ask = lambda folder, mod="note": p.c.req("mod.folder", machine=MACHINE, mod=mod, folder=folder)
    git = lambda *a: subprocess.run(["git", "-C", p.path("项目"), "-c", "user.name=t", "-c", "user.email=t@t", *a], check=True, capture_output=True)
    os.makedirs(p.path("项目/src/deep"))
    os.makedirs(p.path("别处/项目"))
    plain = ask(p.path("项目/src"))["folder"]
    assert plain != ask(p.path("项目"))["folder"], "不在仓库中时，每个目录一个"
    git("init", "-b", "main")
    git("commit", "--allow-empty", "-m", "1")
    main = ask(p.path("项目"))["folder"]
    assert os.path.basename(main).startswith("项目-") and main.endswith(os.path.join("mod-data", "note", os.path.basename(main))), main
    assert os.path.isabs(main) and not os.path.exists(main), "只有写入时才建立"
    assert ask(p.path("项目/src/deep"))["folder"] == main
    git("switch", "-c", "other")
    assert ask(p.path("项目/"))["folder"] == main
    git("worktree", "add", p.path("另一个"), "main")
    other = ask(p.path("另一个"))["folder"]
    assert other != main and os.path.basename(other).startswith("另一个-")
    assert ask(p.path("别处/项目"))["folder"] not in (main, plain), "名字相同，不在同一个地方"
    os.symlink(p.path("项目"), p.path("link"))
    assert ask(p.path("link/src"))["folder"] == main, "经过链接也是同一个"
    assert ask(p.path("项目"), "pdf-reader")["folder"] == main.replace("/note/", "/pdf-reader/")
    assert ask(p.path("已经删除"))["folder"].startswith(os.path.dirname(main)), "目录不在了也有"
    assert "folder" in ask("/") and ask("~")["folder"] == ask(os.path.expanduser("~"))["folder"]
    for folder, mod in (("src", "note"), (p.path("项目"), ""), (p.path("项目"), ".."), (p.path("项目"), "a/b")):
        assert ask(folder, mod)["code"] == "bad_request", (folder, mod)


def test_images(new):
    """保存图片：按时间取名，不覆盖；有一个不能保存时全部不留下"""
    p = Place(new())
    save = lambda *images, folder="docs/images": p.c.req("image.save", machine=MACHINE, folder=p.path(folder), images=list(images))
    data = lambda content, type="png": {"type": type, "data": base64.b64encode(content).decode()}
    contents = [b"\x89PNG\0\xff", b"ab", b"abc", bytes(range(256)) * 12000]
    paths = [save(data(c))["paths"][0] for c in contents]
    names = [os.path.relpath(path, p.path("docs/images")) for path in paths]
    assert all(re.fullmatch(r"\d{8}-\d{6}(-\d+)?\.png", n) for n in names) and len(set(names)) == 4, names
    for path, c in zip(paths, contents):
        with open(path, "rb") as f:
            assert f.read() == c, (path, len(c))
    # 复制文件，原来的还在；一次几个
    p.put("原图.JPG", b"jpg")
    got = save({"type": "jpg", "from": p.path("原图.JPG")}, data(b"x", "jpg"), folder="two")["paths"]
    assert [open(g, "rb").read() for g in got] == [b"jpg", b"x"] and p.content("原图.JPG") == b"jpg", got
    assert got[0].endswith(".jpg") and got[1] == got[0].replace(".jpg", "-2.jpg"), got
    # 不能保存时
    os.mkfifo(p.path("pipe"))
    for bad, code in (({"type": "png", "from": p.path("none")}, "failed"), ({"type": "png", "from": p.path("pipe")}, "failed"),
                      ({"type": "png", "from": "a.png"}, "bad_request"), ({"type": "png", "data": "?"}, "bad_request"),
                      ({"type": "png", "data": ""}, "bad_request"), ({"type": "../x", "data": "eA=="}, "bad_request"), ({"data": "eA=="}, "bad_request")):
        assert save(data(b"first"), bad, folder="bad")["code"] == code, bad
        assert os.listdir(p.path("bad")) == [], bad
    p.put("file", "x")
    assert save(data(b"x"), folder="file")["code"] == "failed" and save(data(b"x"), folder="file/below")["code"] == "failed"
    assert save()["code"] == "bad_request"
    assert p.c.req("image.save", machine=MACHINE, folder="images", images=[data(b"x")])["code"] == "bad_request"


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
