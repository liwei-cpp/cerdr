"""语言服务器的测试：启动、传送消息和结束。用法见 protocol_lab.py。"""
import json, os, signal, sys, tempfile, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import CLEANUP, MACHINE, OwnServer, Repo, main, soon

# 假的语言服务器。收到的每条消息都原样送回，另外：
# exit 结束；garbage 输出别的内容；many 一次送出很多条；split 把一条消息分成几段送出；deaf 以后收到结束的信号也不理会
FAKE = r'''
import json, os, signal, sys, time
here = os.path.dirname(os.path.abspath(sys.argv[0]))
with open(here + "/started", "a") as f: f.write(f"{os.getpid()} {os.getcwd()} {' '.join(sys.argv[1:])}\n")
out = sys.stdout.buffer
def pack(text):
    b = text.encode()
    return b"Content-Type: x\r\nContent-Length: %d\r\n\r\n" % len(b) + b
def put(b): out.write(b); out.flush()
while True:
    n = 0
    while (line := sys.stdin.buffer.readline().strip()):
        if line.lower().startswith(b"content-length:"): n = int(line.split(b":")[1])
    if not n: break
    text = sys.stdin.buffer.read(n).decode()
    if text == "exit": put(pack("再见")); sys.stderr.write("原因在这里\n"); sys.exit(3)
    if text == "garbage": put(b"hello\r\n\r\n")
    elif text == "deaf": signal.signal(signal.SIGTERM, signal.SIG_IGN); put(pack("deaf"))
    elif text == "many": put(b"".join(pack(f"{i} 汉字") for i in range(5000)))
    elif text == "big": [put(pack(str(i) + "字" * 300000)) for i in range(20)]
    elif text == "split":
        b = pack("分成几段 😀")
        for i in range(0, len(b), 7): put(b[i:i + 7]); time.sleep(0.005)
    else: put(pack(text))
'''


class Place:
    """一个临时目录：假的语言服务器，以及一个项目"""

    def __init__(self, client, git=True):
        self.c = client
        self.base = os.path.realpath(tempfile.mkdtemp(prefix="cerdr-test-"))
        CLEANUP.append(self.base)
        self.program = self.base + "/fake-ls"
        with open(self.program, "w") as f:
            f.write("#!/usr/bin/python3 -I\n" + FAKE)
        os.chmod(self.program, 0o755)
        self.project = self.base + "/项目 a"
        if git:
            Repo(self.project)
        self.file = self.put("src/deep/a.cpp")

    def put(self, name):
        path = f"{self.project}/{name}"
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, "a").close()
        return path

    def start(self, client=None, **more):
        return (client or self.c).req("language.start", **{"machine": MACHINE, "file": self.file, "argv": [self.program], "owner": "p1", **more})

    def started(self):
        """启动过的每一个：进程、所在的目录和参数"""
        try:
            with open(self.base + "/started") as f:
                return [(int(pid), rest) for pid, _, rest in (line.rstrip("\n").partition(" ") for line in f)]
        except FileNotFoundError:
            return []

    def send(self, server, text):
        return self.c.req("language.send", machine=MACHINE, server=server, message=text)

    def read(self, server, **more):
        return self.c.req("language.read", machine=MACHINE, server=server, **more)

    def gather(self, server, count):
        got = []
        while len(got) < count:
            r = self.read(server)
            assert "ended" not in r and "code" not in r, r
            got += r["messages"]
        return got


def alive(pid):
    try:
        with open(f"/proc/{pid}/stat") as f:
            return f.read().rsplit(")", 1)[1].split()[0] != "Z"
    except (FileNotFoundError, ProcessLookupError):  # 后一种是打开以后、读取之前结束的
        return False


def test_messages(new):
    """消息原样送到，次序不变，不管怎样分段"""
    p = Place(new())
    r = p.start()
    assert r["root"] == p.project, r
    for text in ('{"a": "中文 \\" 😀"}', "x" * 200000, "split"):
        p.send(r["server"], text)
        assert p.gather(r["server"], 1) == ["分成几段 😀" if text == "split" else text]
    p.send(r["server"], "many")
    assert p.gather(r["server"], 5000) == [f"{i} 汉字" for i in range(5000)]
    p.send(r["server"], "big")  # 超过上限时等着取走，不会丢
    assert [m[:3].rstrip("字") for m in p.gather(r["server"], 20)] == [str(i) for i in range(20)]
    assert p.started()[0][1].split(" ", 2)[0:2] == p.project.split(" "), "在项目的目录里运行"


def test_read_waits(new):
    """没有消息时等着，有了立即应答；一直没有时应答空的"""
    p = Place(new())
    server = p.start()["server"]
    began = time.monotonic()
    assert p.read(server, wait=300) == {"messages": []} and time.monotonic() - began >= 0.29
    p.c.n += 1
    p.c.send(t="req", id=p.c.n, m="language.read", p={"machine": MACHINE, "server": server})
    waiting = p.c.n
    began = time.monotonic()
    p.c.n += 1
    p.c.send(t="req", id=p.c.n, m="language.send", p={"machine": MACHINE, "server": server, "message": "快"})
    while (m := p.c.recv(8)) and m.get("id") != waiting:
        pass
    assert m["ok"] == {"messages": ["快"]} and time.monotonic() - began < 2, m


def test_same_one(new):
    """同一个面板和项目只运行一份；面板、项目或者参数不同时各有一份"""
    p = Place(new())
    first = p.start()
    assert p.start(file=p.put("b.h")) == first
    soon("启动了", p.started)
    assert len(p.started()) == 1
    other = Place(p.c)
    kinds = [p.start(owner="p2"), p.start(argv=[p.program, "--x"]), p.start(file=other.file)]
    assert len({first["server"], *(k["server"] for k in kinds)}) == 4 and kinds[2]["root"] == other.project
    soon("都启动了", lambda: len(p.started()) == 4)
    assert sum(rest.endswith(" --x") for _, rest in p.started()) == 1
    p.c.req("language.stop", machine=MACHINE, server=first["server"])
    again = p.start()  # 正在结束的不能再用
    assert again["server"] != first["server"], again
    p.send(again["server"], "在")
    assert p.gather(again["server"], 1) == ["在"]


def test_not_ready(new):
    """没有安装、没有编译过时不启动，各有自己的错误"""
    p = Place(new())
    assert p.start(argv=["cerdr-no-such-program"])["code"] == "not_installed"
    assert p.start(argv=[p.project + "/src/a.txt"])["code"] == "not_installed", "不能执行的文件"
    needs = ["compile.json", "build/compile.json"]
    assert p.start(needs=needs)["code"] == "not_built" and p.started() == []
    p.put("build/compile.json")
    assert p.start(needs=needs)["root"] == p.project
    p.put("deep/compile.json")
    os.symlink("../../deep/compile.json", p.project + "/src/deep/compile.json")
    for name, found in (("src/deep/a.cpp", "deep"), ("src/b.cpp", "build")):  # 离文件最近的，链接时是真正的那个
        assert "server" in p.start(file=p.put(name), needs=needs, argv=[p.program, "--dir={needs}"])
        soon("参数中是找到的目录", lambda: any(rest.endswith(f" --dir={p.project}/{found}") for _, rest in p.started()))
    outside = Place(p.c, git=False)  # 不在仓库里：找到 needs 的目录就是项目
    r = outside.start()
    assert r["root"] == "", r
    assert outside.start(needs=needs)["code"] == "not_built"
    outside.put("src/compile.json")
    assert outside.start(needs=needs)["root"] == outside.project + "/src"
    assert p.start(file="a.cpp")["code"] == "bad_request"


def test_ends(new):
    """自己结束时，最后的消息和原因都能读到；被要求结束时，它不理会也会结束"""
    p = Place(new())
    server = p.start()["server"]
    p.send(server, "exit")
    got, r = [], {}
    while "ended" not in r:
        r = p.read(server)
        got += r["messages"]
    assert got == ["再见"] and r["ended"] == {"code": 3, "message": "原因在这里"}, r
    assert p.read(server)["code"] == "unknown" and p.send(server, "x")["code"] == "unknown"
    server = p.start()["server"]
    p.send(server, "garbage")
    r = p.read(server)
    while "ended" not in r:
        r = p.read(server)
    assert "不是语言服务器" in r["ended"]["message"], r
    server = p.start()["server"]
    p.send(server, "deaf")
    p.gather(server, 1)
    pid = p.started()[-1][0]
    assert p.c.req("language.stop", machine=MACHINE, server=server) == {} and p.read(server)["code"] == "unknown"
    soon("不理会的也结束", lambda: not alive(pid))


def test_forgotten(new):
    """没有人再读取时自己结束，正在等的不算。窗口关闭时，本机的立即结束"""
    p = Place(new())
    server = p.start(forget=3000)["server"]
    soon("启动", p.started)
    pid = p.started()[0][0]
    for _ in range(6):  # 一共比 forget 长；与下一次之间的间隔要短得多，电脑很忙时也够
        assert p.read(server, wait=700) == {"messages": []}
    assert alive(pid)
    soon("没有人读取以后结束", lambda: not alive(pid), 8)
    assert p.read(server)["code"] == "unknown"
    c = new()
    p.start(c, forget=1500)
    soon("启动", lambda: len(p.started()) == 2)
    pid = p.started()[1][0]
    c.s.close()
    began = time.monotonic()
    soon("关闭以后结束", lambda: not alive(pid), 5)
    if MACHINE == "local":
        assert time.monotonic() - began < 1


def test_declared(new):
    """mod 声明的语言。一种文件只有一个，先安装的优先；没有界面的不能打开"""
    if MACHINE != "local":
        return  # 只与本机的设置有关
    with OwnServer() as s:
        c = s.client()
        assert c.req("catalog.get")["languages"] == [], "没有自带的"
        s.write("mods/lang-cpp/mod.json", json.dumps({"id": "lang-cpp", "title": "C++", "languages": [
            {"id": "cpp", "extensions": [".cpp", ".h"], "server": ["clangd", "--dir={needs}"], "needs": ["a.json"], "unbuiltSign": "x"}]}))
        soon("读到第一个", lambda: c.req("catalog.get")["languages"])
        cpp = c.req("catalog.get")["languages"][0]
        assert cpp["server"][0] == "clangd" and cpp["mod"] == "lang-cpp" and cpp["unbuiltSign"] == "x", cpp
        s.write("mods/my-c/mod.json", json.dumps({"id": "my-c", "title": "我的", "languages": [
            {"id": "c", "extensions": [".C", ".h"], "server": ["ccls"]}]}))

        def now():
            return {l["id"]: l for l in c.req("catalog.get")["languages"]}
        soon("读到新的 mod", lambda: "c" in now())
        assert now()["c"]["extensions"] == [".c"] and now()["cpp"]["extensions"] == [".cpp", ".h"], now()
        mod = next(m for m in c.req("catalog.get")["mods"] if m["id"] == "my-c")
        assert not mod["openable"] and not mod["adjustable"], mod
        w = c.req("workspace.create", folder="/")["workspace"]
        assert "没有界面" in c.req("panel.open", workspace=w, mod="my-c")["message"]
        for wrong, why in (({"provides": ["text.edit"]}, "没有 main"), ({"languages": [{"id": "x", "extensions": ["cpp"], "server": ["a"]}]}, "例如 .cpp"),
                           ({"languages": [{"id": "x", "extensions": [".x"]}]}, "缺少 server"), ({"languages": []}, "缺少 main"),
                           ({"languages": [{"id": "x", "extension": [".x"], "server": ["a"]}]}, "是不是 extensions")):
            s.write("mods/my-c/mod.json", json.dumps({"id": "my-c", "title": "我的", "languages": [
                {"id": "c", "extensions": [".h"], "server": ["ccls"]}], **wrong}))
            soon(why, lambda: any("my-c" in x and why in x for x in c.req("catalog.get")["problems"]))


main(globals())
