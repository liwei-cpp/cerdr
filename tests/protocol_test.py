"""通过协议测试 server。用法：protocol_test.py <cerdr-server> <local|remote>

remote：第二个 server 充当另一台机器，中间加入延迟。两种方式运行相同的测试。
"""
import base64, concurrent.futures, json, os, shutil, socket, subprocess, sys, tempfile, time, traceback

SERVER, WHERE = os.path.abspath(sys.argv[1]), sys.argv[2]
HERE = os.path.dirname(os.path.abspath(__file__))
MACHINE = "local" if WHERE == "local" else "fake"
SHIFT, CTRL, ALT = 1, 2, 4
CLEANUP = []  # server 停止后才能删除的目录


class Client:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(path)
        self.buf, self.n, self.events, self.rows, self.head = b"", 0, [], {}, {}
        self.send(t="hello", protocol=1, role="window", caps=[], unknown_field=1)
        assert self.recv(5)["t"] == "hello"

    def send(self, **m):
        self.s.sendall(json.dumps(m).encode() + b"\n")

    def recv(self, timeout):
        end = time.monotonic() + timeout
        while b"\n" not in self.buf:
            self.s.settimeout(max(0.001, end - time.monotonic()))
            try:
                d = self.s.recv(1 << 20)
            except (TimeoutError, BlockingIOError):
                return None
            assert d, "连接被关闭"
            self.buf += d
        line, self.buf = self.buf.split(b"\n", 1)
        m = json.loads(line)
        if m["t"] == "term.screen":
            if m["full"]:
                self.rows = {}
            self.head = m
            for row in m["lines"]:
                self.rows[row[0]] = row
        return m

    def req(self, method, **p):
        self.n += 1
        self.send(t="req", id=self.n, m=method, p=p)
        while True:
            m = self.recv(8)
            assert m, f"{method} 没有应答"
            if m["t"] == "res" and m["id"] == self.n:
                return m.get("ok", m.get("err"))
            self.events.append(m)

    def line(self, y):
        out, x = "", 0
        for rx, cw, text, *_ in self.rows.get(y, [y, []])[1]:
            out += " " * (rx - x) + text
            x = rx + cw * len(text)
        return out

    def screen(self):
        return "\n".join(self.line(y) for y in sorted(self.rows))

    def until(self, what, cond, timeout=10):
        end = time.monotonic() + timeout
        while not cond():
            left = end - time.monotonic()
            assert left > 0, f"等不到：{what}\n--- 画面\n{self.screen()}"
            if m := self.recv(left):
                self.events.append(m)

    def open(self, *argv, cols=60, rows=10):
        r = self.req("term.create", machine=MACHINE, argv=list(argv), cols=cols, rows=rows, cwd="/", attach=True)
        assert r.get("term", "").startswith(MACHINE + "/"), r
        self.term = r["term"]
        return r["term"]

    def info(self):
        """最近一次收到的终端信息"""
        return next((e for e in reversed(self.events) if e["t"] == "term.info" and e["term"] == self.term), {})

    def state(self):
        return (self.info().get("status") or {}).get("state")

    def to(self, type_, **m):
        self.send(t="term." + type_, term=self.term, **m)


def test_text_and_colors(new):
    c = new()
    c.open("sh", "-c", r"printf '\033[1;31mred\033[0m ok \033[44m  \033[0m\n中文ab 👨‍👩‍👧 end\n'; sleep 60")
    c.until("第二行", lambda: "end" in c.line(1))
    red = c.rows[0][1][0]
    assert red[:3] == [0, 1, "red"] and red[3] > 0 and red[4] == -1 and red[5] & 1, red
    assert any(r[4] >= 0 for r in c.rows[0][1]), "有底色的空格应当保留"
    runs = c.rows[1][1]
    assert runs[0][:3] == [0, 2, "中文"] and runs[1][:3] == [4, 1, "ab"], runs


def test_typing_and_keys(new):
    c = new()
    c.open("sh", "-c", "stty raw -echo; echo ready; od -An -c")
    c.until("ready", lambda: "ready" in c.screen())
    c.to("key", key="a", text="A", mods=SHIFT, base=97)
    c.to("text", text="中")
    c.to("key", key="c", text="", mods=CTRL, base=99, action="release")
    c.to("key", key="c", mods=CTRL, base=99)
    c.to("key", key="b", text="b", mods=ALT, base=98)
    c.to("key", key="arrow_up")
    c.to("paste", text="x\ny")
    c.to("text", text="0123456789" * 2)
    c.until("按键字节", lambda: "x" in c.screen())
    got = " ".join(c.screen().split())
    assert "A 344 270 255 003 033 b 033 [ A x \\r y" in got, got


def test_modern_keys_and_bracketed_paste(new):
    c = new()
    c.open("sh", "-c", r"printf '\033[>1u\033[?2004h'; stty -echo -icanon; echo ready; od -An -c")
    c.until("ready", lambda: "ready" in c.screen())
    c.to("key", key="enter", mods=SHIFT)
    c.to("paste", text="hi")
    c.to("text", text="0123456789" * 2)
    c.until("粘贴结束标记", lambda: "2 0 1 ~" in " ".join(c.screen().split()))
    got = " ".join(c.screen().split())
    assert "033 [ 1 3 ; 2 u" in got, got
    assert "033 [ 2 0 0 ~ h i 033 [ 2 0 1 ~" in got, got


def test_survives_disconnect(new):
    c = new()
    term = c.open("sh", "-c", "echo before; sleep 1.2; echo after; sleep 60")
    c.until("before", lambda: "before" in c.screen())
    c.s.close()
    time.sleep(1.5)
    d = new()
    assert term in [t["term"] for t in d.req("term.list", machine=MACHINE)["terms"]]
    d.req("term.attach", term=term, cols=60, rows=10)
    d.until("断开期间的输出", lambda: "before" in d.screen() and "after" in d.screen())


def test_resize(new):
    c = new()
    c.open("sh", "-c", "trap 'stty size' WINCH; echo ready; while :; do sleep 0.05; done")
    c.until("ready", lambda: "ready" in c.screen())
    c.to("resize", cols=90, rows=20)
    c.until("新的尺寸", lambda: "20 90" in c.screen() and c.head["cols"] == 90)


def test_scroll_select_copy(new):
    c = new()
    c.open("sh", "-c", "seq 1 500; echo 'hello big world'; sleep 60")
    c.until("输出完成", lambda: "world" in c.screen())
    y = next(y for y in c.rows if "hello" in c.line(y))
    c.to("select", action="start", kind="word", x=7, y=y)
    c.until("选中一个词", lambda: any(len(r) > 2 for r in c.rows.values()))
    assert c.req("term.copy", term=c.term)["text"] == "big"
    c.to("select", action="extend", x=12, y=y)
    assert c.req("term.copy", term=c.term)["text"] == "big world"
    c.to("select", action="start", kind="char", x=0, y=y - 1)
    c.to("select", action="extend", x=4, y=y)
    assert c.req("term.copy", term=c.term)["text"] == "500\nhello"
    c.to("select", action="clear")
    c.to("wheel", lines=-100)
    c.until("滚动到历史输出", lambda: "400" in c.screen() and "hello" not in c.screen())
    total, offset, shown = c.head["scroll"]
    assert offset + shown < total
    c.to("key", key="a", text="a", base=97)
    c.until("输入后回到底部", lambda: "hello" in c.screen())


def test_mouse_and_alternate_screen(new):
    c = new()
    c.open("sh", "-c", r"printf '\033[?1049h\033[?1000h\033[?1006h'; stty -echo -icanon; echo ready; od -An -c")
    c.until("鼠标模式", lambda: "ready" in c.screen() and c.head["mouse"])
    c.to("mouse", action="press", button=1, x=2.5, y=3.5)
    c.to("wheel", lines=1, x=0.5, y=0.5)
    c.to("text", text="0123456789ABCDEF")
    c.until("鼠标数据", lambda: "6 5 ; 1 ; 1 M" in " ".join(c.screen().split()))
    assert "033 [ < 0 ; 3 ; 4 M" in " ".join(c.screen().split()), c.screen()


def exit_event(c, kept):
    c.until("结束事件", lambda: any(e["t"] == "term.exit" and e["term"] == c.term and e["kept"] == kept for e in c.events))
    return next(e for e in c.events if e["t"] == "term.exit" and e["term"] == c.term and e["kept"] == kept)


def osc(text):
    return f"printf '\\033]7501;{text}\\007'; "


def test_program_status(new):
    c = new()
    msg = base64.b64encode("允许写入 a.txt？".encode()).decode()
    c.open("sh", "-c", "read x; " + osc("state=working:app=demo:progress=40") + "read x; "
           + osc(f"state=blocked:kind=permission:id=sub:msg={msg}") + "read x; " + osc("state=clear:id=sub")
           + "read x; " + osc("state=done") + "read x; " + osc("state=done") + "exec sleep 60")
    c.to("text", text="\n")
    c.until("工作中", lambda: c.state() == "working")
    s = c.info()["status"]
    assert (s["app"], s["progress"], s["kind"]) == ("demo", 40, "") and s["age"] < 5000, s
    c.to("text", text="\n")
    c.until("等待用户", lambda: c.state() == "blocked")
    s = c.info()["status"]
    assert (s["app"], s["kind"], s["message"]) == ("demo", "permission", "允许写入 a.txt？"), s
    listed = next(t for t in c.req("term.list", machine=MACHINE)["terms"] if t["term"] == c.term)
    assert listed["status"]["state"] == "blocked", listed
    c.to("text", text="\n")
    c.until("恢复工作", lambda: c.state() == "working")
    c.to("text", text="\n")
    c.until("完成", lambda: c.state() == "done")
    c.to("focus", focused=True)
    c.until("看过后变为空闲", lambda: c.state() == "idle")
    c.to("focus", focused=False)
    c.to("text", text="\n")
    c.until("再次完成", lambda: c.state() == "done")


def test_status_of_ended_program(new):
    """agent 异常结束时来不及清除状态，不能一直显示“工作中”。"""
    c = new()
    c.open("bash", "-ic", "sh -c \"" + osc("state=working") .replace("\\", "\\\\") + "sleep 0.3\"; read x")
    c.until("工作中", lambda: c.state() == "working")
    c.until("状态已清除", lambda: c.info()["status"] is None)


def test_status_query(new):
    """Claude Code 等程序先询问终端是否支持，得到应答才报告。"""
    c = new()
    c.open("sh", "-c", r"stty raw -echo; printf '\033]7501;?\033\\'; od -An -c -N 10")
    c.until("应答", lambda: "7 5 0 1 ; ?" in " ".join(c.screen().split()))


def test_notice_and_title(new):
    c = new()
    c.open("sh", "-c", r"read x; printf '\033]2;⠂ 修改登录\007\033]777;notify;Demo;需要你\u202e确认\007'; read x; printf '\007'; sleep 60")
    c.to("text", text="\n")
    c.until("通知", lambda: c.info().get("notice"))
    c.until("标题", lambda: c.info()["title"] == "修改登录")
    assert c.info()["notice"]["text"].startswith("Demo：需要你"), c.info()
    c.to("focus", focused=True)
    c.until("看过后消失", lambda: c.info()["notice"] is None)
    assert c.req("term.list", machine=MACHINE).get("current", "").startswith(MACHINE)


def test_folder_branch_and_name(new):
    c, base = new(), tempfile.mkdtemp(prefix="cerdr-test-")
    try:
        os.makedirs(base + "/repo/.git")
        os.makedirs(base + "/repo/sub")
        with open(base + "/repo/.git/HEAD", "w") as f:
            f.write("ref: refs/heads/feature/login\n")
        c.open("sh", "-c", f"cd {base}/repo/sub; exec sleep 60")
        c.until("目录和分支", lambda: c.info().get("branch") == "feature/login")
        assert c.info()["cwd"] == base + "/repo/sub", c.info()
        assert c.info()["project"] == base + "/repo", c.info()
        assert c.req("term.rename", term=c.term, name="登录\n页面")["name"] == "登录 页面"
        c.until("名字", lambda: c.info()["name"] == "登录 页面")
    finally:
        shutil.rmtree(base)


def test_project_of_a_folder(new):
    """同一仓库的 worktree 属于同一个项目，子模块是单独的项目。"""
    c, base = new(), os.path.realpath(tempfile.mkdtemp(prefix="cerdr-test-"))
    CLEANUP.append(base)
    git = lambda *a, cwd: subprocess.run(
        ["git", "-c", "user.name=t", "-c", "user.email=t@example.com", "-c", "protocol.file.allow=always", *a],
        cwd=cwd, check=True, capture_output=True, env={**os.environ, "GIT_CONFIG_GLOBAL": "/dev/null"})
    os.makedirs(base + "/app/src")
    os.makedirs(base + "/lib")
    os.makedirs(base + "/plain")
    for repo in ("/lib", "/app"):
        git("init", "-q", "-b", "main", cwd=base + repo)
        git("commit", "-q", "--allow-empty", "-m", "x", cwd=base + repo)
    git("worktree", "add", "-q", "-b", "fix", base + "/app-fix", cwd=base + "/app")
    git("submodule", "add", "-q", base + "/lib", "lib", cwd=base + "/app")
    c.open("sh")
    for folder, project, branch in (("/app/src", "/app", "main"), ("/app-fix", "/app", "fix"),
                                    ("/app/lib", "/app/lib", "main"), ("/plain", "", "")):
        c.to("text", text=f"cd {base}{folder}\n")
        want = (base + folder, project and base + project, branch)
        c.until(folder, lambda: (c.info()["cwd"], c.info()["project"], c.info()["branch"]) == want)
        # repo 是工作目录的根，worktree 与主仓库不同
        assert c.info()["repo"] == {"/app/src": base + "/app", "/plain": ""}.get(folder, base + folder), c.info()


def test_unresponsive_folder(new):
    """一个终端所在的目录没有响应时（例如断开的网络盘），其它终端不受影响，server 也能正常停止。"""
    a, b, base = new(), new(), tempfile.mkdtemp(prefix="cerdr-test-")
    CLEANUP.append(base)
    os.makedirs(base + "/repo/.git")
    os.mkfifo(base + "/repo/.git/HEAD")  # 打开后一直不返回
    a.open("cat")
    b.open("sh", "-c", f"cd {base}/repo; exec sleep 60")
    b.until("进入目录", lambda: b.info().get("cwd") == base + "/repo")
    for i in range(3):
        a.to("text", text=f"line-{i}\n")
        a.until("仍有反应", lambda: f"line-{i}" in a.screen(), 2)
        time.sleep(0.4)


def test_command_and_close(new):
    c = new()
    r = c.req("term.create", machine=MACHINE, command="echo start; sleep 60 | cat", cwd="/", cols=60, rows=10, attach=True)
    c.term = r["term"]
    assert r["command"] == "echo start; sleep 60 | cat", r
    c.until("开始", lambda: "start" in c.screen())
    c.req("term.close", term=c.term)
    exit_event(c, kept=False)


def test_exit_and_errors(new):
    c = new()
    term = c.open("sh", "-c", "echo bye; exit 3")
    assert exit_event(c, kept=True)["code"] == 3
    # 出错退出时保留画面，直到用户关闭
    d = new()
    assert d.req("term.attach", term=term, cols=50, rows=8)["exit"] == 3
    d.until("留下的画面", lambda: "bye" in d.screen())
    d.term = term
    for m in ({"type_": "text", "text": "x"}, {"type_": "key", "key": "enter"}, {"type_": "resize", "cols": 40, "rows": 6}):
        d.to(**m)
    d.req("term.close", term=term)
    exit_event(c, kept=False)
    assert c.req("term.attach", term=term)["code"] == "unknown_term"
    c.open("sh", "-c", "echo fine")
    exit_event(c, kept=False)
    assert "fine" in c.screen()
    assert "nonexistent" in c.req("term.create", machine=MACHINE, argv=["nonexistent-cmd"])["message"]
    assert "/no/such/dir" in c.req("term.create", machine=MACHINE, cwd="/no/such/dir")["message"]
    assert c.req("no.such", machine=MACHINE)["code"] == "unknown_method"
    assert c.req("term.create", machine="mars")["code"] == "unknown_machine"
    c.send(t="from.the.future", x=1)
    c.to("future_input", x=1)
    assert "terms" in c.req("term.list", machine=MACHINE)


def test_flood_with_stalled_window(new):
    """大量输出且窗口停止读取时，server 不能无限积压，恢复后要直接看到最新画面。"""
    c = new()
    c.open("sh", "-c", r"i=0; while [ $i -lt 60 ]; do seq 1 20000 | sed 's/$/ \o033[3'$((i%8))'mcolored text here/'; i=$((i+1)); done; echo FINISHED; sleep 60",
           cols=120, rows=40)
    time.sleep(4)
    before = len(c.buf)
    t = time.monotonic()
    c.until("最后的画面", lambda: "FINISHED" in c.screen(), 25)
    received = sum(len(json.dumps(e)) for e in c.events) + before
    assert received < 12e6, f"积压了 {received / 1e6:.1f} MB"
    print(f"    恢复读取后 {time.monotonic() - t:.2f} 秒追上，共收到 {received / 1e6:.2f} MB")


def panels(client, workspace):
    """工作区中的面板，工作区已关闭时为 None"""
    found = [w for w in client.req("workspace.list")["workspaces"] if w["workspace"] == workspace]
    return found[0]["panels"] if found else None


def test_workspace_and_its_terminal(new):
    c = new()
    w = c.req("workspace.create", machine=MACHINE, folder="/tmp", argv=["cat"], cols=60, rows=10, attach=True)
    assert w["folder"] == "/tmp" and [p["function"] for p in w["panels"]] == ["terminal.open"], w
    c.term = w["panels"][0]["input"]["term"]
    assert c.term.startswith(MACHINE + "/") and w["panels"][0]["mod"] == "terminal", w
    c.to("text", text="hello\n")
    c.until("能够输入", lambda: "hello" in c.screen())
    c.req("workspace.rename", workspace=w["workspace"], name="审阅")
    c.req("workspace.select", workspace=w["workspace"])
    d = new()  # 重新打开窗口后内容不变
    again = d.req("workspace.list")
    assert next(x for x in again["workspaces"] if x["workspace"] == w["workspace"])["name"] == "审阅"
    # 一个终端只属于一个工作区
    owners = [x["workspace"] for x in again["workspaces"] for p in x["panels"] if p["input"].get("term") == c.term]
    assert owners == [w["workspace"]], owners
    c.to("key", key="d", mods=CTRL, base=100)
    c.until("程序结束后工作区关闭", lambda: any(
        e["t"] == "workspace.closed" and e["workspace"] == w["workspace"] for e in c.events))
    assert panels(c, w["workspace"]) is None


def test_workspace_errors(new):
    c = new()
    before = {w["workspace"] for w in c.req("workspace.list")["workspaces"]}
    r = c.req("workspace.create", machine=MACHINE, folder="/no/such/dir")
    assert "/no/such/dir" in r.get("message", ""), r
    mine = [e for e in c.events if e["t"] == "workspace.info" and e["folder"] == "/no/such/dir"]
    assert not mine, mine
    assert before is not None and c.req("workspace.close", workspace="w9999")["code"] == "unknown_workspace"
    assert c.req("panel.close", panel="p9999")["code"] == "unknown_panel"


def test_terminal_from_elsewhere_gets_a_workspace(new):
    c = new()
    term = c.open("cat")

    def owner():
        return [e for e in c.events if e["t"] == "workspace.info" and e["panels"]
                and e["panels"][0]["input"].get("term") == term]
    c.until("得到自己的工作区", owner)
    c.req("workspace.close", workspace=owner()[0]["workspace"])
    c.until("关闭工作区时终端也结束", lambda: any(e["t"] == "term.exit" and e["term"] == term for e in c.events))
    c.until("工作区关闭", lambda: any(e["t"] == "workspace.closed" and e["workspace"] == owner()[0]["workspace"]
                                  for e in c.events))


def test_restart_in_the_same_panel(new):
    c = new()
    w = c.req("workspace.create", machine=MACHINE, folder="/tmp", command="echo broken; exit 7", cols=60, rows=10)
    panel, old = w["panels"][0]["panel"], w["panels"][0]["input"]["term"]
    c.until("出错后保留", lambda: any(e["t"] == "term.info" and e["term"] == old and e.get("exit") == 7
                                 for e in c.events))
    r = c.req("panel.restart", panel=panel, cols=60, rows=10)
    fresh = r["panels"][0]
    assert fresh["panel"] == panel and fresh["input"]["term"] != old, r
    c.until("旧的终端消失", lambda: any(e["t"] == "term.exit" and e["term"] == old and not e["kept"] for e in c.events))
    assert [p["panel"] for p in panels(c, w["workspace"])] == [panel]
    c.until("再次出错", lambda: any(e["t"] == "term.info" and e["term"] == fresh["input"]["term"] and e.get("exit") == 7
                                for e in c.events))
    c.req("panel.close", panel=panel)
    c.until("关闭", lambda: any(e["t"] == "workspace.closed" and e["workspace"] == w["workspace"] for e in c.events))


class OwnServer:
    """使用单独设置的 server，测试 mod、功能和 layout 时不影响其它测试"""

    def __enter__(self):
        self.base = tempfile.mkdtemp(prefix="cerdr-test-")
        self.config = self.base + "/config"
        self.start()
        return self

    def start(self):
        env = {**ENV, "CERDR_CONFIG_DIR": self.config, "CERDR_STATE_DIR": self.base + "/state"}
        self.process = subprocess.Popen([SERVER, "--dir", self.base + "/run"], env=env)
        for _ in range(200):
            if os.path.exists(self.base + "/run/server.sock"):
                break
            time.sleep(0.02)

    def stop(self):
        self.process.terminate()
        self.process.wait(5)

    def client(self):
        return Client(self.base + "/run/server.sock")

    def write(self, path, content):
        full = f"{self.config}/{path}"
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "w") as f:
            f.write(content if isinstance(content, str) else json.dumps(content))

    def mod(self, id_, **fields):
        self.write(f"mods/{id_}/Main.qml", "import Cerdr\nPanel {}\n")
        self.write(f"mods/{id_}/mod.json", {"id": id_, "title": id_, "main": "Main.qml", **fields})

    def __exit__(self, *_):
        self.stop()
        shutil.rmtree(self.base, ignore_errors=True)


def providers(catalog, function):
    return next((f["providers"] for f in catalog["functions"] if f["id"] == function), None)


def test_choice_of_mods(_):
    """安装、卸载、出错和安全模式。后安装的排在先安装的之后，自带的排在最后。"""
    with OwnServer() as s:
        c = s.client()

        def latest():
            return next((e for e in reversed(c.events) if e["t"] == "catalog.changed"), {"functions": []})

        def wait(what, order):
            c.until(what, lambda: providers(latest(), "workspace.list") == order, 5)

        assert providers(c.req("catalog.get"), "workspace.list") == ["workspaces"]
        s.mod("z-list", provides=["workspace.list"], scope="window")
        wait("发现新安装的 mod", ["z-list", "workspaces"])
        s.mod("a-list", provides=["workspace.list"], scope="window")
        wait("按安装顺序", ["z-list", "a-list", "workspaces"])
        revision = next(m["revision"] for m in latest()["mods"] if m["id"] == "a-list")
        s.write("mods/a-list/parts/Row.qml", "import QtQuick\nItem {}\n")
        c.until("修改后版本变化", lambda: next(m["revision"] for m in latest()["mods"] if m["id"] == "a-list") != revision, 5)

        s.write("mods/z-list/mod.json", '{\n"id": "z-list",\n oops\n}')
        c.until("指出错误的位置", lambda: any("z-list" in p and "第 3 行" in p for p in latest()["problems"]), 5)
        assert providers(latest(), "workspace.list") == ["z-list", "a-list", "workspaces"], "应继续使用上一个可用版本"

        s.stop()  # 重新启动后仍记得安装顺序
        s.mod("z-list", provides=["workspace.list"], scope="window")
        s.start()
        c = s.client()
        assert providers(c.req("catalog.get"), "workspace.list") == ["z-list", "a-list", "workspaces"]
        safe = c.req("catalog.get", safe=True)
        assert providers(safe, "workspace.list") == ["workspaces"] and all(m["bundled"] for m in safe["mods"])
        assert providers(c.req("catalog.get", safe=False), "workspace.list") == ["z-list", "a-list", "workspaces"]

        shutil.rmtree(s.config + "/mods/z-list")
        c.events.clear()
        wait("卸载后改用下一个", ["a-list", "workspaces"])
        s.mod("terminal", provides=["terminal.open"])  # 不能冒充自带的 mod
        c.until("名称冲突", lambda: any("已有名为 terminal" in p for p in latest()["problems"]), 5)
        assert providers(latest(), "terminal.open") == ["terminal"]
        assert next(m for m in latest()["mods"] if m["id"] == "terminal")["bundled"]


def test_function_files(_):
    with OwnServer() as s:
        define = {"id": "acme/db.query", "version": 1, "title": "查询", "description": "查询数据库", "input": {}}
        s.write("functions/acme/db.query.json", define)
        s.mod("db", provides=["acme/db.query", "acme/other"])
        s.write("mods/db/functions/acme/other.json", {**define, "id": "acme/other"})
        s.write("mods/db/functions/acme/db.query.json", {**define, "title": "不同的定义"})
        s.write("functions/bad.json", {"id": "wrong", "version": 1})
        c = s.client()
        c.until("读取完成", lambda: any(e["t"] == "catalog.changed" and len(e["problems"]) == 2 for e in c.events), 5)
        r = c.req("catalog.get")
        assert providers(r, "acme/db.query") == ["db"] and providers(r, "acme/other") == ["db"], r["functions"]
        assert any("bad.json" in p and "文件名" in p for p in r["problems"]), r["problems"]
        assert any("不同的定义" in p for p in r["problems"]), r["problems"]


def test_panels_without_terminal(_):
    """不含终端的 layout，以及终端结束后仍有其它面板的工作区。"""
    with OwnServer() as s:
        s.mod("notes", placement="bottom")
        s.write("layouts/plain.json", {"workspace": [], "placements": [{"mod": "notes", "area": "right", "size": 300}]})
        c = s.client()
        c.until("发现 mod", lambda: any(e["t"] == "catalog.changed" and any(m["id"] == "notes" for m in e["mods"])
                                      for e in c.events), 5)
        w = c.req("workspace.create", folder="/tmp", argv=["cat"])
        term = w["panels"][0]["input"]["term"]
        p = c.req("panel.open", workspace=w["workspace"], mod="notes", input={"a": 1})
        assert p["area"] == "bottom" and p["input"] == {"a": 1}, p
        assert c.req("panel.open", workspace=w["workspace"], mod="notes", input={"a": 2})["panel"] == p["panel"]
        c.req("panel.save", panel=p["panel"], state={"text": "草稿"})
        c.req("term.close", term=term)
        c.until("终端结束", lambda: any(e["t"] == "term.exit" for e in c.events))
        left = panels(s.client(), w["workspace"])
        assert [(x["mod"], x["state"]) for x in left] == [("notes", {"text": "草稿"})], left
        c.req("panel.close", panel=p["panel"])
        assert panels(c, w["workspace"]) is None

        c.events.clear()
        s.write("settings.json", '{ "layout": "plain" } // 可以写注释\n')
        c.until("换用新的 layout", lambda: any(e["t"] == "catalog.changed" and e["layout"].get("workspace") == []
                                        for e in c.events), 5)
        w = c.req("workspace.create", folder="/tmp")
        assert w["panels"] == [] and c.req("term.list")["terms"] == [], w
        p = c.req("panel.open", workspace=w["workspace"], mod="notes")
        assert (p["area"], p["size"]) == ("right", 300), p
        p = c.req("panel.open", workspace=w["workspace"], function="terminal.open")
        assert p["input"]["term"] == c.req("term.list")["terms"][0]["term"], p
        assert c.req("panel.open", workspace=w["workspace"], function="no.such")["code"] == "no_provider"
        assert c.req("panel.open", function="workspace.new", input={"folder": "/"})["scope"] == "window"


def settled(c, check, what="读取完成"):
    """文件的改动稍后才会读取，等到内容符合条件，并返回它。"""
    found = []
    def ready():
        found[:] = [c.req("catalog.get")]
        return check(found[0])
    c.until(what, ready, 5)
    return found[0]


def test_triggers(_):
    """用户的规则优先；mod 不能占用已有的快捷键；有错误的一条不影响其余的。"""
    with OwnServer() as s:
        c = s.client()

        def rule(catalog, on):
            return [t["call"] for t in catalog["triggers"] if t["on"] == on]

        first = c.req("catalog.get")
        assert rule(first, "key:ctrl+shift+n") == ["workspace.new"], first["triggers"]
        assert rule(first, "key:ctrl+shift+c") == [], "终端自己使用的快捷键"
        s.mod("viewer")
        s.write("mods/viewer/triggers.json", [
            {"on": "key:Shift+Ctrl+Y", "call": "text.edit"}, {"on": "key:ctrl+shift+n", "call": "text.edit"},
            {"on": "key:ctrl+shift+c", "call": "text.edit"}, {"on": "key:ctrl+shift+t", "call": "text.edit"},
            {"on": "click.path", "call": "view", "match": "*.pdf"}])
        s.write("triggers.json", [
            {"on": "key:ctrl+shift+t", "call": "mod.menu"}, {"on": "key:ctrl+shift+w", "call": None},
            {"on": "click.path", "call": "mine", "match": "*.md"},
            {"on": "key:x", "call": "mod.menu"}, {"on": "key:ctrl+oops", "call": "mod.menu"}, {"on": "key:f5"}])
        r = settled(c, lambda e: rule(e, "key:ctrl+shift+y") and rule(e, "key:ctrl+shift+t") == ["mod.menu"])
        assert rule(r, "key:ctrl+shift+n") == ["workspace.new"] and rule(r, "key:ctrl+shift+w") == [], r["triggers"]
        assert rule(r, "click.path") == ["mine", "view", "text.edit"], r["triggers"]
        text = "\n".join(r["problems"])
        for part in ("ctrl+shift+n 已经用于", "ctrl+shift+c 已经用于", "第 4 条：快捷键 x 需要", "第 5 条：不认识", "第 6 条：缺少 call"):
            assert part in text, (part, r["problems"])
        assert "ctrl+shift+t 已经用于" not in text, "用户自己改过的快捷键不必提示"
        safe = c.req("catalog.get", safe=True)
        assert rule(safe, "key:ctrl+shift+t") == ["workspace.create"] and not safe["problems"], safe


def test_toolbar(_):
    """layout 指定的按钮，加上最近使用的三个。按钮的位置不随使用而移动。"""
    with OwnServer() as s:
        for name in "abcde":
            s.mod(name, provides=["x/view"] if name == "e" else [])
        s.mod("list", provides=["workspace.list"], scope="window")
        s.write("layouts/mine.json", {"toolbar": [{"function": "x/view", "icon": "eye.svg"}, {"mod": "gone"}]})
        s.write("settings.json", {"layout": "mine"})
        c = s.client()

        def buttons():
            return [b["mod"] for b in c.req("catalog.get")["toolbar"]]

        names = {*"abcde", "list"}
        r = settled(c, lambda e: names <= {m["id"] for m in e["mods"]} and e["toolbar"])
        assert r["toolbar"] == [{"mod": "e", "function": "x/view", "icon": s.config + "/layouts/eye.svg"}], r["toolbar"]
        assert {m["id"] for m in r["mods"] if m["openable"]} == set("abcde") | {"terminal"}, r["mods"]
        assert [e["function"] for e in r["layout"]["window"]] == ["mod.bar"], "自动补上工具栏"
        for name in ("a", "b", "c", "a", "list", "e", "none"):
            c.req("mod.used", mod=name)
        assert buttons() == ["e", "a", "b", "c"]
        c.req("mod.used", mod="d")  # b 最久没有使用
        assert buttons() == ["e", "a", "d", "c"]
        s.stop()  # 重新启动后仍然记得
        s.start()
        c = s.client()
        assert buttons() == ["e", "a", "d", "c"]
        shutil.rmtree(s.config + "/mods/a")
        settled(c, lambda e: [b["mod"] for b in e["toolbar"]] == ["e", "d", "c"], "卸载后按钮消失")
        c.req("mod.used", mod="b")
        assert buttons() == ["e", "b", "d", "c"]


def test_new_menu_and_mod_workspace(_):
    """新建菜单由用户设置；工作区可以以一个 mod 为主体，不含终端。"""
    with OwnServer() as s:
        c = s.client()
        normal = [{"title": "Claude Code", "command": "claude"}, {"title": "终端"}]
        assert c.req("catalog.get")["settings"]["newMenu"] == normal
        s.mod("reader", placement="right")
        s.mod("bar", scope="window")
        mine = [{"title": "PDF", "mod": "reader"}, {"title": "终端"}]
        s.write("settings.json", {"newMenu": [*mine, {"title": "没有", "mod": "gone"}, {"command": "x"},
                                              {"title": "共用", "mod": "bar"}]})
        r = settled(c, lambda e: e["settings"]["newMenu"] == mine and len(e["problems"]) == 3)
        assert any("“没有”" in p and "gone" in p for p in r["problems"]), r["problems"]
        assert c.req("catalog.get", safe=True)["settings"]["newMenu"] == [{"title": "终端"}]
        c.req("catalog.get", safe=False)

        os.makedirs(s.base + "/repo/.git")
        os.makedirs(s.base + "/repo/docs")
        with open(s.base + "/repo/.git/HEAD", "w") as f:
            f.write("ref: refs/heads/main\n")
        w = c.req("workspace.create", mod="reader", folder=s.base + "/repo/docs", input={"file": "/a.pdf"})
        assert [(p["mod"], p["area"], p["input"]) for p in w["panels"]] == [("reader", "main", {"file": "/a.pdf"})], w
        assert c.req("term.list")["terms"] == []
        c.until("所属的项目", lambda: next(x for x in c.req("workspace.list")["workspaces"]
                                       if x["workspace"] == w["workspace"])["project"] == s.base + "/repo")
        home = c.req("workspace.create", mod="reader", folder="~")
        assert home["folder"] == ENV["HOME"], home
        assert c.req("workspace.create", mod="gone")["code"] == "no_mod"
        assert c.req("workspace.create", mod="bar")["code"] == "bad_request"
        assert len(c.req("workspace.list")["workspaces"]) == 2


ENV = {k: v for k, v in os.environ.items() if not k.startswith(("CERDR", "CLAUDE"))} | {"LC_ALL": "C.UTF-8"}


def main():
    base = tempfile.mkdtemp(prefix="cerdr-test-")
    env = {**ENV, "CERDR_CONFIG_DIR": base + "/config", "CERDR_STATE_DIR": base + "/state"}
    args = [SERVER, "--dir", base + "/a"]
    if WHERE == "remote":
        link = [sys.executable, "-I", HERE + "/delay_relay.py", "100", SERVER, "--stdio", "--dir", base + "/b"]
        args += ["--machine", "fake=" + json.dumps(link)]
    server = subprocess.Popen(args, env=env)
    path, failed = base + "/a/server.sock", 0
    try:
        for _ in range(200):
            if os.path.exists(path):
                break
            time.sleep(0.02)
        def run(name, fn):
            t, clients = time.monotonic(), []

            def new():
                clients.append(Client(path))
                return clients[-1]

            try:
                fn(new)
                print(f"ok   {name} ({time.monotonic() - t:.2f}s)", flush=True)
                return True
            except Exception:
                print(f"FAIL {name}\n{traceback.format_exc()}", flush=True)
                return False
            finally:
                for c in clients:
                    c.s.close()

        # 各项测试使用各自的终端，同时运行也顺便检验它们互不影响
        tests = [(k, v) for k, v in globals().items() if k.startswith("test_")]
        with concurrent.futures.ThreadPoolExecutor(6) as pool:
            failed = list(pool.map(lambda t: run(*t), tests)).count(False)
        assert server.poll() is None, "server 异常退出"
    finally:
        server.terminate()
        try:
            server.wait(5)
        except subprocess.TimeoutExpired:  # 不能留下卡住的进程
            server.kill()
            print("FAIL server 没有响应停止信号", flush=True)
            failed += 1
        if WHERE == "remote":  # 模拟的远程 server 在后台运行，单独停止
            try:
                Client(base + "/b/server.sock").send(t="req", id=1, m="server.stop")
                time.sleep(0.2)
            except OSError:
                pass
        for d in [base, *CLEANUP]:
            shutil.rmtree(d, ignore_errors=True)
    sys.exit(1 if failed else 0)


main()
