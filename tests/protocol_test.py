"""通过协议测试 server。用法：protocol_test.py <cerdr-server> <local|remote> [名字中含有的词]

remote：第二个 server 充当另一台机器，中间加入延迟。两种方式运行相同的测试。
"""
import base64, concurrent.futures, json, os, shutil, signal, socket, subprocess, sys, tempfile, time, traceback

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


def test_running_program(new):
    """前台有没有程序在运行，决定关闭终端前要不要询问用户。"""
    c = new()
    c.term = c.req("term.create", machine=MACHINE, cwd="/", cols=60, rows=10, attach=True)["term"]
    c.until("提示符", lambda: c.screen().strip())
    assert c.info()["program"] is None, c.info()
    for line, name in (("sleep 60", "sleep"), ("sleep 61 | cat", "sleep"), ("sleep 62 &", None)):
        c.to("text", text=line + "\r")
        c.until(line, lambda: c.info()["program"] == name and line in c.screen(), 5)
        if name:
            c.to("key", key="c", mods=2)
            c.until("回到提示符", lambda: c.info()["program"] is None, 5)
    c.to("text", text="kill %1\r")
    # 直接启动的程序就是终端的主进程，没有提示符；结束后只留下画面，不算在运行
    d = new()
    term = d.open("sh", "-c", "read x; exit 3")
    d.until("开始", lambda: d.info().get("program") == "sh")
    d.to("text", text="\r")
    exit_event(d, kept=True)
    d.until("已结束", lambda: d.info()["program"] is None)
    d.req("term.close", term=term)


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


def shape(client, workspace):
    """工作区怎样摆放面板，面板用 mod 的名称表示"""
    w = next(w for w in client.req("workspace.list")["workspaces"] if w["workspace"] == workspace)
    names = {p["panel"]: p["mod"] for p in w["panels"]}

    def named(node):
        if "panel" in node:
            return {**node, "panel": names[node["panel"]]}
        if "tabs" in node:
            return {**node, "tabs": [names[p] for p in node["tabs"]]}
        return {k: [named(n) for n in v] if k in ("row", "column") else v for k, v in node.items()}
    return named(w["tree"])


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

    def start(self, **more):
        env = {**ENV, "CERDR_CONFIG_DIR": self.config, "CERDR_STATE_DIR": self.base + "/state", **more}
        self.process = subprocess.Popen([SERVER, "--dir", self.base + "/run"], env=env)
        for _ in range(200):  # 文件出现以后，还要等它开始接受连接
            try:
                with socket.socket(socket.AF_UNIX) as probe:
                    probe.connect(self.base + "/run/server.sock")
                break
            except OSError:
                time.sleep(0.02)

    def stop(self):
        self.process.terminate()
        self.process.wait(5)

    def restart(self, **more):
        self.stop()
        self.start(**more)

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
        assert p["input"] == {"a": 1}, p
        assert shape(c, w["workspace"]) == {"column": [{"panel": "terminal"}, {"panel": "notes", "height": 0.35}]}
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
        assert w["panels"] == [] and w["tree"] == {} and c.req("term.list")["terms"] == [], w
        p = c.req("panel.open", workspace=w["workspace"], mod="notes")
        assert shape(c, w["workspace"]) == {"panel": "notes", "width": 300}
        p = c.req("panel.open", workspace=w["workspace"], function="terminal.open")
        assert p["input"]["term"] == c.req("term.list")["terms"][0]["term"], p
        assert shape(c, w["workspace"]) == {"row": [{"panel": "terminal"}, {"panel": "notes", "width": 300}]}
        assert c.req("panel.open", workspace=w["workspace"], function="no.such")["code"] == "no_provider"
        p = c.req("panel.open", function="workspace.new", input={"folder": "/"})
        assert p["scope"] == "window" and p["panel"] == "" and not p["titled"], p


def test_arrangement(_):
    """面板怎样摆放：位置记在切分树中，关闭后再打开仍回到原处。"""
    with OwnServer() as s:
        for id_, more in {"a": {}, "b": {}, "low": {"placement": "bottom"}, "files": {"placement": "left"},
                          "again": {"multiple": True}, "one": {"provides": ["x/view"]}, "two": {"provides": ["x/view"]}}.items():
            s.mod(id_, **more)
        s.write("functions/x/view.json", {"id": "x/view", "version": 1, "title": "看", "description": "看", "input": {}})
        c = s.client()
        settled(c, lambda e: len([m for m in e["mods"] if not m["bundled"]]) == 7 and not e["problems"])
        assert c.req("catalog.get")["layout"]["window"]["tree"] == {
            "row": [{"panel": "0", "width": 250, "line": False},
                    {"column": [{"panel": "1", "height": 34}, {"content": True}]}]}

        w = c.req("workspace.create", folder="/tmp")["workspace"]
        opened = {}

        def open_(**what):
            p = c.req("panel.open", workspace=w, **what)
            opened[p["mod"]] = p["panel"]

        for mod in ("a", "low", "b", "files"):
            open_(mod=mod)
        term, a, b = {"panel": "terminal"}, {"panel": "a", "width": 0.4}, {"panel": "b", "width": 0.4}
        low, files = {"panel": "low", "height": 0.35}, {"panel": "files", "width": 250, "line": False}
        assert shape(c, w) == {"row": [files, {"column": [term, low]}, {"column": [a, b]}]}, shape(c, w)
        c.req("panel.close", panel=opened["a"])
        c.req("panel.close", panel=opened["files"])
        assert shape(c, w) == {"row": [{"column": [term, low]}, b]}
        open_(mod="a")
        c.req("panel.close", panel=opened["low"])
        open_(function="terminal.open")
        assert shape(c, w) == {"row": [term, term, {"column": [a, b]}]}, "a 仍在 b 的上面"

        # 位置属于功能，换用另一个 mod 后不变
        for mod in ("a", "b"):
            c.req("panel.close", panel=opened[mod])
        open_(function="x/view", mod="one")
        open_(mod="b")
        c.req("panel.use", panel=opened["one"], mod="two")
        two = {"panel": "two", "width": 0.4}
        assert shape(c, w) == {"row": [term, term, {"column": [b, two]}]}
        c.req("panel.close", panel=opened["one"])
        open_(function="x/view", mod="one")
        assert shape(c, w)["row"][2]["column"][1]["panel"] == "one"

        # layout 直接写切分树
        s.write("layouts/tree.json", {
            "window": {"row": [{"content": True}, {"function": "workspace.list", "size": 300}]},
            "workspace": {"row": [
                {"mod": "gone", "open": True},
                {"column": [{"function": "terminal.open", "open": 2}, {"column": [{"mod": "a"}, {"mod": "b", "size": 0.5}]}]},
                {"function": "x/view", "size": 500},
                {"mod": "again", "open": True, "together": "column", "input": {"n": 1}}]}})
        s.write("settings.json", {"layout": "tree"})
        r = settled(c, lambda e: isinstance(e["layout"].get("workspace"), dict))
        assert r["layout"]["window"]["tree"] == {
            "column": [{"panel": "0", "height": 34}, {"row": [{"content": True}, {"panel": "1", "width": 300}]}]}, "补上工具栏"
        w = c.req("workspace.create", folder="/tmp")["workspace"]
        again = {"panel": "again"}
        assert shape(c, w) == {"row": [term, term, again]}, shape(c, w)
        assert next(iter(p["input"] for p in panels(c, w) if p["mod"] == "again")) == {"n": 1}
        for what in ({"mod": "low"}, {"mod": "b"}, {"function": "x/view"}, {"mod": "again"}):
            open_(**what)
        view = {"panel": "two", "width": 500}  # 上面为这个功能选过 two
        assert shape(c, w) == {"row": [{"column": [{"row": [term, term]}, {"panel": "b", "height": 0.5}]}, view,
                                       {"column": [again, again]}, {"panel": "low", "width": 0.4}]}, "没有写 other 时放在最右边"

        # 有错误时说明原因，继续使用原来的
        for part, wrong, why in (("workspace", {"row": []}, "row"), ("workspace", {"content": True}, "content"),
                                 ("workspace", {"row": [{"size": 3}]}, "function"), ("window", {"other": True}, "content")):
            s.write("layouts/tree.json", {part: wrong})
            r = settled(c, lambda e: any("tree.json" in p and part in p and why in p for p in e["problems"]))
            assert r["layout"]["window"]["tree"]["column"][0]["panel"] == "0"


def test_several_in_one_place(_):
    """一个位置放几个面板：打开时按窗口报告的大小决定左右、上下或标签页，之后不变。"""
    with OwnServer() as s:
        s.mod("small", multiple=True, minimum={"width": 100, "height": 50})
        s.mod("plain", multiple=True)
        s.mod("wrong", minimum=5)
        c = s.client()
        r = settled(c, lambda e: any("minimum" in p for p in e["problems"]))
        assert {"small", "plain"} <= {m["id"] for m in r["mods"]}
        cell = {"cellWidth": 16, "cellHeight": 40, "scale": 2}  # 屏幕上的像素，因此一格是 8 × 20
        # 终端至少 80 列、12 行，加上四周的空白和标题栏：652 × 280；两份之间有一条线
        wide, high, small = {"width": 1305, "height": 300}, {"width": 1304, "height": 561}, {"width": 1304, "height": 560}

        def start(mod, *sizes):
            """依次打开几个，窗口报告的是当时每个面板的大小"""
            w = c.req("workspace.create", folder="/tmp", **({} if mod == "terminal" else {"mod": mod}))["workspace"]
            for size in sizes:
                ids = [p["panel"] for p in panels(c, w)]
                what = {"function": "terminal.open"} if mod == "terminal" else {"mod": mod}
                c.req("panel.open", workspace=w, **what, **cell, **({"sizes": dict.fromkeys(ids, size)} if size else {}))
            return w

        def is_(w, how, n):
            c.until(f"有 {n} 个面板", lambda: len(panels(c, w)) == n)
            ids = [p["panel"] for p in panels(c, w)]
            tree = next(x for x in c.req("workspace.list")["workspaces"] if x["workspace"] == w)["tree"]
            assert tree == {how: ids if how == "tabs" else [{"panel": i} for i in ids]}, tree

        for size, how in ((wide, "row"), (high, "column"), (small, "tabs"), (None, "row"), ({"width": 0, "height": 9}, "row")):
            is_(start("terminal", size), how, 2)
        # 沿用现有的方向，放不下时改为标签页，不会改为另一个方向。之后不再改回去
        is_(start("terminal", {"width": 3000, "height": 900}, {"width": 980, "height": 900}), "row", 3)
        is_(start("terminal", {"width": 3000, "height": 900}, {"width": 970, "height": 900}), "tabs", 3)
        w = start("terminal", small, {"width": 3000, "height": 900})
        is_(w, "tabs", 3)
        first, second, third = panels(c, w)
        assert all(p["titled"] for p in (first, second, third)), "有几个终端时都有标题栏"
        c.req("panel.close", panel=second["panel"])
        is_(w, "tabs", 2)
        c.req("panel.close", panel=third["panel"])
        c.until("只剩一个，没有标题栏", lambda: [p["titled"] for p in panels(c, w)] == [False])
        c.req("panel.open", workspace=w, function="terminal.open", **cell, sizes={first["panel"]: wide})
        is_(w, "row", 2)  # 只剩一个之后重新决定

        # 其它 mod 按像素，没有写时用默认值；还要加上标题栏的高度
        is_(start("small", {"width": 201, "height": 70}), "row", 2)
        is_(start("small", {"width": 200, "height": 157}), "column", 2)
        is_(start("small", {"width": 200, "height": 156}), "tabs", 2)
        is_(start("plain", {"width": 641, "height": 100}), "row", 2)
        is_(start("plain", {"width": 640, "height": 100}), "tabs", 2)

        # layout 指定的优先
        for how in ("tabs", "column", "row"):
            s.write("layouts/mine.json", {"workspace": {"row": [{"function": "terminal.open", "open": 1, "together": how}]}})
            s.write("settings.json", {"layout": "mine"})
            settled(c, lambda e: e["settings"].get("layout") == "mine" and e["layout"].get("workspace", {}) ==
                    {"row": [{"function": "terminal.open", "open": 1, "together": how}]})
            is_(start("terminal", {"width": 5000, "height": 90}, {"width": 60, "height": 9000}), how, 3)
        s.write("layouts/mine.json", {"workspace": {"row": [{"function": "terminal.open", "together": "pile"}]}})
        settled(c, lambda e: any("mine.json" in p and "together" in p for p in e["problems"]))


def test_moving_panels(_):
    """用户拖动分界线和面板：只试一试时不改变；关闭后再打开仍在新的位置；几个中的一个拖出来只影响它自己。"""
    with OwnServer() as s:
        for id_, more in {"a": {}, "b": {}, "c": {}, "files": {"placement": "left"}}.items():
            s.mod(id_, **more)
        c = s.client()
        settled(c, lambda e: len([m for m in e["mods"] if not m["bundled"]]) == 4)

        def start(*mods):
            c.req("layout.restore", workspace="")  # 不受前面的调整影响
            w = c.req("workspace.create", folder="/tmp")["workspace"]
            for m in mods:
                c.req("panel.open", workspace=w, **({"function": "terminal.open"} if m == "terminal" else {"mod": m}))
            return w

        def id_of(w, name):
            """a 或 terminal，第二个终端写成 terminal2"""
            found = [p["panel"] for p in panels(c, w) if p["mod"] == name.rstrip("2")]
            return found[name.endswith("2")]

        def move(w, what, to, edge, **more):
            return c.req("panel.move", panel=id_of(w, what), to=to and id_of(w, to), edge=edge, **more)

        def reopen(w, name):
            n = len(panels(c, w))
            c.req("panel.close", panel=id_of(w, name))
            c.until("已经关闭", lambda: len(panels(c, w)) == n - 1)
            c.req("panel.open", workspace=w, **({"function": "terminal.open"} if name.startswith("terminal") else {"mod": name}))

        def refused(r):
            assert r.get("code") == "bad_request", r

        term, third = {"panel": "terminal"}, 1 / 3
        def p(name, **size):
            return {"panel": name, **size}

        # 分界线：第一个没有指定大小的占用其余的空间，按像素的仍按像素，别的按比例
        w = start("a", "b", "files")
        files = p("files", width=250, line=False)
        assert shape(c, w) == {"row": [files, term, {"column": [p("a", width=0.4), p("b", width=0.4)]}]}
        c.req("workspace.resize", workspace=w, path=[], sizes=[300, 449, 250])  # 只有后两项之间有线
        right = {"column": [p("a", width=0.4), p("b", width=0.4)], "width": 0.25}
        assert shape(c, w) == {"row": [{**files, "width": 300}, term, right]}
        c.req("workspace.resize", workspace=w, path=[2], sizes=[150, 249])
        right["column"][1]["height"] = 249 / 400
        assert shape(c, w)["row"][2] == right
        reopen(w, "b")
        assert shape(c, w)["row"][2] == right
        for path, sizes in (([], [300, 699]), ([1], [1, 2]), ([7], [1, 2]), ([-1], [1, 2]), ([2], [0, 400]), ([2], ["x", 1])):
            assert "code" in c.req("workspace.resize", workspace=w, path=path, sizes=sizes), (path, sizes)
        assert shape(c, w)["row"][2] == right

        c.req("workspace.resize", workspace=w, path=[], sizes=[400, 300, 299])  # 合计超过 60%，都按比例
        assert shape(c, w) == {"row": [{**files, "width": 0.4}, term, {**right, "width": 0.299}]}, shape(c, w)

        # 拖到面板的边缘只切分那个面板，拖到工作区的边缘切分整个工作区
        w = start("a", "b")
        before = shape(c, w)
        tried = move(w, "b", "terminal", "bottom", **{"try": True})["tree"]
        assert shape(c, w) == before, "只试一试"
        assert move(w, "b", "terminal", "bottom")["tree"] == tried
        assert shape(c, w) == {"row": [{"column": [term, p("b", height=0.5)]}, p("a", width=0.4)]}, shape(c, w)
        reopen(w, "b")
        assert shape(c, w) == {"row": [{"column": [term, p("b", height=0.5)]}, p("a", width=0.4)]}, "关闭后再打开位置不变"
        move(w, "a", "b", "right")
        assert shape(c, w) == {"column": [term, {"row": [p("b"), p("a", width=0.5)], "height": 0.5}]}, shape(c, w)
        move(w, "a", "", "right")
        assert shape(c, w) == {"row": [{"column": [term, p("b", height=0.5)]}, p("a", width=third)]}, shape(c, w)
        move(w, "a", "", "top")
        assert shape(c, w) == {"column": [p("a", height=third), term, p("b", height=0.5)]}, shape(c, w)
        move(w, "a", "b", "bottom")
        assert shape(c, w) == {"column": [term, p("b", height=0.25), p("a", height=0.25)]}, "与它平分"
        move(w, "terminal", "a", "bottom")  # 占用其余空间的也能移动
        assert shape(c, w) == {"column": [p("b", height=0.25), p("a", height=0.25), term]}, shape(c, w)
        for what, to, edge in (("a", "a", "left"), ("a", "b", "center"), ("a", "b", "middle")):
            refused(move(w, what, to, edge))
        refused(c.req("panel.move", panel=id_of(w, "a"), to="p999", edge="left"))
        refused(move(start(), "terminal", "", "left"))  # 只有一个面板

        # 几个终端：拖出来的一个有自己的位置，关闭后这个位置就没有了，以后打开的仍与原来的在一起
        w = start("terminal", "a")
        assert shape(c, w) == {"row": [term, term, p("a", width=0.4)]}
        first, second = id_of(w, "terminal"), id_of(w, "terminal2")
        move(w, "terminal2", "a", "bottom")
        assert shape(c, w) == {"row": [term, {"column": [p("a", width=0.4), term]}]}, shape(c, w)
        reopen(w, "terminal2")
        assert shape(c, w) == {"row": [term, term, p("a", width=0.4)]}, shape(c, w)
        # 放到其中一个的旁边，先把它们拆开
        move(w, "a", "terminal", "bottom")
        assert shape(c, w) == {"row": [{"column": [term, p("a", height=0.5)]}, term]}, shape(c, w)
        move(w, "terminal2", "terminal", "top")
        assert shape(c, w) == {"column": [term, term, p("a", height=0.5)]}, shape(c, w)
        # 放到中间排成标签页，再从中拖出来
        move(w, "terminal2", "terminal", "center")
        assert shape(c, w) == {"column": [{"tabs": ["terminal", "terminal"]}, p("a", height=0.5)]}, shape(c, w)
        refused(move(w, "terminal", "terminal2", "center"))
        move(w, "terminal", "terminal", "left")
        assert shape(c, w) == {"column": [{"row": [p("terminal", width=0.5), term]}, p("a", height=0.5)]}, shape(c, w)


def test_saved_arrangement(_):
    """用户的调整：以后照此摆放，不影响别的工作区里已经打开的；能恢复，也能另存为新的 layout。"""
    with OwnServer() as s:
        for id_, more in {"a": {}, "b": {}, "main-mod": {"placement": "main"}}.items():
            s.mod(id_, **more)
        c = s.client()
        settled(c, lambda e: len([m for m in e["mods"] if not m["bundled"]]) == 3)

        def start(*mods, **more):
            w = c.req("workspace.create", folder="/tmp", **more)["workspace"]
            for m in mods:
                c.req("panel.open", workspace=w, **({"function": "terminal.open"} if m == "terminal" else {"mod": m}))
            return w

        def id_of(w, name, i=0):
            return [p["panel"] for p in panels(c, w) if p["mod"] == name][i]

        def close(w, name):
            n = len(panels(c, w))
            c.req("panel.close", panel=id_of(w, name))
            c.until("已经关闭", lambda: len(panels(c, w)) == n - 1)

        def layout():
            return c.req("catalog.get")["layout"]

        def adjusted(w):
            return next(x for x in c.req("workspace.list")["workspaces"] if x["workspace"] == w)["adjusted"]

        term = {"panel": "terminal"}
        right = {"row": [term, {"panel": "a", "width": 0.4}]}
        below = {"column": [term, {"panel": "a", "height": 0.5}]}
        early, busy, w = start(), start("a"), start("a")
        assert layout()["id"] == "main" and layout()["adjusted"] is False
        first = layout()["window"]["tree"]
        c.req("panel.move", panel=id_of(w, "a"), to=id_of(w, "terminal"), edge="bottom", **{"try": True})
        assert layout()["adjusted"] is False and not adjusted(w)
        c.req("panel.move", panel=id_of(w, "a"), to=id_of(w, "terminal"), edge="bottom")
        assert layout()["adjusted"] is True and adjusted(w) and not adjusted(busy)
        assert shape(c, w) == below and shape(c, start("a")) == below, "以后新建的工作区"
        assert shape(c, busy) == right, "已经打开的不动"
        c.req("panel.open", workspace=early, mod="a")
        assert shape(c, early) == below, "原来就有的工作区，以后打开的也照新的摆放"
        close(busy, "a")
        c.req("panel.open", workspace=busy, mod="a")
        assert shape(c, busy) == below

        # 整个窗口的列表和工具栏
        c.req("layout.resize", path=[], sizes=[300, 900])
        assert layout()["window"]["tree"]["row"][0] == {"panel": "0", "width": 300, "line": False}
        assert "code" in c.req("layout.resize", path=[], sizes=[300])
        c.until("通知窗口", lambda: any(e["t"] == "catalog.changed" and e["layout"]["window"]["tree"]["row"][0]["width"] == 300
                                   for e in c.events))

        # 重新启动后还在；安全模式下不使用，也不保存
        s.restart()
        c = s.client()
        assert layout()["window"]["tree"]["row"][0]["width"] == 300 and shape(c, start("a")) == below
        c.req("catalog.get", safe=True)
        assert layout()["window"]["tree"] == first and layout()["adjusted"] is False
        w = start()
        c.req("panel.open", workspace=w, function="terminal.open")
        c.req("panel.move", panel=id_of(w, "terminal", 1), to="", edge="top")
        assert list(shape(c, w)) == ["column"] and adjusted(w)
        assert c.req("layout.save", name="safe")["code"] == "bad_request"
        c.req("catalog.get", safe=False)
        assert shape(c, start("a")) == below

        # 只影响自己的：几个终端中的一个；不使用 layout、以某个 mod 为主体的工作区
        w = start("terminal", "a")
        before = shape(c, start("a", "b"))
        c.req("panel.move", panel=id_of(w, "terminal", 1), to=id_of(w, "a"), edge="right")
        assert shape(c, start("a", "b")) == before
        w = start("a", "b", mod="main-mod")
        c.req("panel.move", panel=id_of(w, "main-mod"), to="", edge="right")
        moved = shape(c, w)
        assert moved["row"][-1]["panel"] == "main-mod", moved
        assert shape(c, start("a", "b")) == before
        close(w, "b")
        c.req("panel.open", workspace=w, mod="b")
        assert shape(c, w) == moved, "这个工作区自己记得"
        c.req("layout.restore", workspace=w)
        assert shape(c, w)["row"][0]["panel"] == "main-mod" and not adjusted(w), shape(c, w)

        # 恢复
        assert layout()["adjusted"] is False and layout()["window"]["tree"] == first
        assert shape(c, start("a")) == right
        w, other = start("a"), start("a")
        c.req("panel.move", panel=id_of(w, "a"), to="", edge="left")
        c.req("layout.resize", path=[], sizes=[320, 880])
        c.req("layout.restore", workspace=w)
        assert shape(c, w) == shape(c, other) == right and layout()["window"]["tree"] == first
        # 拖回原处也算没有调整
        c.req("layout.resize", path=[], sizes=[320, 880])
        assert layout()["adjusted"] is True
        c.req("layout.resize", path=[], sizes=[250, 950])
        assert layout()["adjusted"] is False

        # 另存：写成文件并改用它，设置中的注释不变；原来的恢复
        c.req("panel.move", panel=id_of(w, "a"), to=id_of(w, "terminal"), edge="bottom")
        c.req("layout.resize", path=[], sizes=[280, 920])
        tree = layout()["window"]["tree"]
        for bad in ("", " ", "../x", "a/b", ".hidden", "main"):
            assert c.req("layout.save", name=bad)["code"] == "bad_request", bad
        s.write("settings.json", '{\n  // 我的说明\n  "newMenu": [{"title": "终端"}]\n}\n')
        os.makedirs(s.config + "/layouts", exist_ok=True)
        os.chmod(s.config + "/settings.json", 0o600)
        os.chmod(s.config, 0o500)  # 设置写不进去时，什么都不留下
        r = c.req("layout.save", name="我的 布局")
        os.chmod(s.config, 0o700)
        assert "settings.json" in r["message"] and os.listdir(s.config + "/layouts") == [], r
        assert c.req("layout.save", name="我的 布局") == {"layout": "我的 布局"}
        assert os.stat(s.config + "/settings.json").st_mode & 0o777 == 0o600
        settled(c, lambda e: e["layout"]["id"] == "我的 布局")
        settings = open(s.config + "/settings.json").read()
        assert settings == '{\n  "layout": "我的 布局",\n  // 我的说明\n  "newMenu": [{"title": "终端"}]\n}\n', settings
        assert layout()["window"]["tree"] == tree and layout()["adjusted"] is False
        assert shape(c, w) == below and shape(c, start("a")) == below
        assert [t["function"] for t in c.req("catalog.get")["toolbar"]][:2] == ["terminal.open", "diff.view"]
        assert not c.req("catalog.get")["problems"], c.req("catalog.get")["problems"]
        assert "已经有" in c.req("layout.save", name="我的 布局")["message"]
        # 在新的 layout 中继续调整，保存在它的名下
        c.req("panel.move", panel=id_of(w, "a"), to="", edge="top")
        assert layout()["adjusted"] is True and shape(c, start("a")) == shape(c, w) != below
        s.write("settings.json", '{"other": {"layout": "x"}, "layout" : "main" /* 改回来 */ }')
        settled(c, lambda e: e["layout"]["id"] == "main")
        assert layout()["adjusted"] is False and layout()["window"]["tree"] == first and shape(c, start("a")) == right
        c.req("layout.resize", path=[], sizes=[280, 920])
        assert c.req("layout.save", name="second") == {"layout": "second"}
        r = settled(c, lambda e: e["layout"]["id"] == "second")
        assert r["settings"]["other"] == {"layout": "x"}, r["settings"]
        # layout 文件改过以后，以文件为准
        c.req("layout.resize", path=[], sizes=[290, 910])
        content = json.load(open(s.config + "/layouts/second.json"))
        content["window"]["row"][0]["width"] = 200
        s.write("layouts/second.json", content)
        r = settled(c, lambda e: e["layout"]["window"]["tree"]["row"][0]["width"] == 200)
        assert r["layout"]["adjusted"] is False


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
        r = settled(c, lambda e: names <= {m["id"] for m in e["mods"]} and e["settings"].get("layout") == "mine")
        assert r["toolbar"] == [{"mod": "e", "function": "x/view", "icon": s.config + "/layouts/eye.svg"}], r["toolbar"]
        assert {m["id"] for m in r["mods"] if m["openable"]} == set("abcde") | {"terminal", "review"}, r["mods"]
        assert [e["function"] for e in r["layout"]["window"]["panels"]] == ["mod.bar"], "自动补上工具栏"
        assert r["layout"]["window"]["tree"] == {"column": [{"panel": "0", "height": 34}, {"content": True}]}
        assert (r["layout"]["bar"], r["layout"]["covers"]) == ("panel-bar", []), r["layout"]

        # 每个面板上的 mod 由 layout 指定，用户不能自己打开
        for name in ("glow", "pet"):
            s.mod(name, scope="panel")
        for name in ("bar1", "bar2"):
            s.mod(name, scope="panel", provides=["panel.bar"])
        mine = {"toolbar": [{"function": "x/view", "icon": "eye.svg"}, {"mod": "gone"}]}
        s.write("layouts/mine.json", mine | {"panel": [{"mod": "pet"}, {"mod": "bar2"}, {"mod": "gone"}, {"mod": "a"}, {"mod": "glow"}, {"mod": "pet"}]})
        r = settled(c, lambda e: e["layout"]["covers"] == ["pet", "glow"])
        assert r["layout"]["bar"] == "bar2", r["layout"]
        assert not {m["id"] for m in r["mods"] if m["openable"]} & {"glow", "pet", "bar1", "bar2"}
        version = {m["id"]: m["revision"] for m in r["mods"]}
        assert c.req("mod.failed", mod="pet", revision=version["pet"], message="坏了") == {"mod": ""}
        assert c.req("mod.failed", mod="bar2", revision=version["bar2"], function="panel.bar", message="坏了") == {"mod": "bar1"}
        r = c.req("catalog.get")["layout"]
        assert (r["bar"], r["covers"]) == ("bar1", ["glow"]), "不能用的不显示，标题栏总是有"
        assert c.req("layout.save", name="copy") == {"layout": "copy"}
        assert json.load(open(s.config + "/layouts/copy.json"))["panel"][0] == {"mod": "pet"}, "另存时不丢"
        for name in ("glow", "pet", "bar1", "bar2"):
            shutil.rmtree(s.config + "/mods/" + name)
        s.write("layouts/mine.json", mine)
        s.write("settings.json", {"layout": "mine"})
        settled(c, lambda e: e["layout"]["id"] == "mine" and "panel" not in e["layout"] and "bar1" not in {m["id"] for m in e["mods"]})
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
        # 能做的事已经有按钮的，不再增加一个；还能做别的，就仍然需要
        s.mod("same", provides=["x/view"])
        s.mod("more", provides=["x/view", "x/other"])
        settled(c, lambda e: {"same", "more"} <= {m["id"] for m in e["mods"]})
        c.req("mod.used", mod="same")
        assert buttons() == ["e", "b", "d", "c"]
        c.req("mod.used", mod="more")
        assert buttons() == ["e", "b", "d", "more"]


def test_new_menu_and_mod_workspace(_):
    """新建菜单由用户设置；工作区可以以一个 mod 为主体，不含终端。"""
    with OwnServer() as s:
        c = s.client()
        assert c.req("catalog.get")["settings"]["newMenu"] == [{"title": "终端"}]
        s.mod("reader", placement="right")
        s.mod("bar", scope="window")
        mine = [{"title": "Claude Code", "command": "claude"}, {"title": "PDF", "mod": "reader"}, {"title": "终端"}]
        s.write("settings.json", {"newMenu": [*mine, {"title": "没有", "mod": "gone"}, {"command": "x"},
                                              {"title": "共用", "mod": "bar"}]})
        r = settled(c, lambda e: e["settings"]["newMenu"] == mine and len(e["problems"]) == 3)
        assert any("“没有”" in p and "gone" in p for p in r["problems"]), r["problems"]
        assert c.req("catalog.get", safe=True)["settings"]["newMenu"] == [mine[0], mine[2]]  # 只去掉用户的 mod
        c.req("catalog.get", safe=False)

        os.makedirs(s.base + "/repo/.git")
        os.makedirs(s.base + "/repo/docs")
        with open(s.base + "/repo/.git/HEAD", "w") as f:
            f.write("ref: refs/heads/main\n")
        w = c.req("workspace.create", mod="reader", folder=s.base + "/repo/docs", input={"file": "/a.pdf"})
        assert [(p["mod"], p["input"]) for p in w["panels"]] == [("reader", {"file": "/a.pdf"})], w
        assert w["tree"] == {"panel": w["panels"][0]["panel"]}, "作为主体，不使用它建议的位置"
        assert c.req("term.list")["terms"] == []
        c.req("panel.open", workspace=w["workspace"], function="terminal.open")
        assert shape(c, w["workspace"]) == {"row": [{"panel": "reader"}, {"panel": "terminal"}]}
        c.until("所属的项目", lambda: next(x for x in c.req("workspace.list")["workspaces"]
                                       if x["workspace"] == w["workspace"])["project"] == s.base + "/repo")
        home = c.req("workspace.create", mod="reader", folder="~")
        assert home["folder"] == ENV["HOME"], home
        assert c.req("workspace.create", mod="gone")["code"] == "no_mod"
        assert c.req("workspace.create", mod="bar")["code"] == "bad_request"
        assert len(c.req("workspace.list")["workspaces"]) == 2

        # 还没有读完所属的项目时就打开了终端，读完以后仍然更新
        os.makedirs(s.base + "/slow/.git")
        head = s.base + "/slow/.git/HEAD"
        os.mkfifo(head)
        w = c.req("workspace.create", mod="reader", folder=s.base + "/slow")
        assert w["project"] == ""
        c.req("panel.open", workspace=w["workspace"], function="terminal.open")
        with open(head, "w") as f:  # 有人读取时才会继续
            with open(head + ".new", "w") as new:
                new.write("ref: refs/heads/main\n")
            os.rename(head + ".new", head)
            f.write("ref: refs/heads/main\n")
        soon("读完所属的项目", lambda: next(x for x in c.req("workspace.list")["workspaces"]
                                    if x["workspace"] == w["workspace"])["project"] == s.base + "/slow", 4)


REVIEW = {"id": "x/review", "version": 1, "title": "审阅", "description": "请用户审阅", "agent": True,
          "input": {"repo": {"type": "path", "required": True}, "base": {"type": "string", "default": "HEAD"},
                    "depth": {"type": "int"}, "all": {"type": "bool"}},
          "output": {"summary": {"type": "string"},
                     "comments": {"type": "object[]", "fields": {"line": {"type": "int", "required": True}}}}}
SHOW = {"id": "x/show", "version": 1, "title": "显示", "description": "显示一个文件", "agent": True,
        "input": {"file": {"type": "path", "required": True}}}


def soon(what, cond, timeout=10):
    """等待文件等不会带来消息的变化。Client.until 只在收到消息后重新检查"""
    end = time.monotonic() + timeout
    while not cond():
        assert time.monotonic() < end, f"等不到：{what}"
        time.sleep(0.02)


def mod_panels(c, workspace):
    w = next((w for w in c.req("workspace.list")["workspaces"] if w["workspace"] == workspace), {"panels": []})
    return {p["panel"]: p for p in w["panels"] if p["mod"] != "terminal"}


def in_terminal(c, **more):
    """新建一个有终端的工作区，返回终端和工作区"""
    w = c.req("workspace.create", folder="/", argv=["sleep", "60"], cols=60, rows=10, **more)
    return w["panels"][0]["input"]["term"], w["workspace"]


def test_calls(_):
    """一次功能调用：检查输入，打开面板，恰好返回一个结果。"""
    with OwnServer() as s:
        s.write("functions/x/review.json", REVIEW)
        s.write("functions/x/show.json", SHOW)
        s.mod("main-viewer", provides=["x/review", "x/show"])
        s.mod("other", provides=["x/review"])
        s.restart()
        c = s.client()
        term, w = in_terminal(c)
        good = {"repo": "/tmp"}
        for given, reason in [({}, "缺少 repo"), ({"repo": "a/b"}, "绝对路径"), ({**good, "depth": "3"}, "整数"),
                              ({**good, "all": 1}, "真或假"), ({**good, "bse": "x"}, "base")]:
            r = c.req("call.start", function="x/review", input=given, term=term)
            assert r["code"] == "bad_input" and reason in r["message"], r
        assert c.req("call.start", function="x/none", term=term)["code"] == "unknown_function"
        assert c.req("call.start", function="text.edit", input={"file": "/a"}, term=term)["code"] == "no_provider"
        assert c.req("call.start", function="panel.close", term=term)["code"] == "unsupported"
        assert c.req("call.start", function="workspace.list", term=term)["code"] == "unsupported"
        assert mod_panels(c, w) == {}, "输入不合格时不打开面板"

        # 完成：检查结果，返回给等待的人，关闭面板。结束之后仍能取得结果
        waiting = s.client()
        call = c.req("call.start", function="x/review", input={**good, "depth": 3.0}, term=term)["call"]
        waiting.n += 1
        waiting.send(t="req", id=waiting.n, m="call.wait", p={"call": call})
        [(panel, info)] = mod_panels(c, w).items()
        assert info["call"] == call and info["mod"] == "main-viewer", info
        assert info["input"] == {"repo": "/tmp", "base": "HEAD", "depth": 3}, info
        assert c.req("call.finish", panel=panel, output={"comments": [{"text": "x"}]})["code"] == "bad_output"
        assert waiting.recv(0.2) is None or all(e["t"] != "res" for e in waiting.events)
        assert c.req("call.finish", panel=panel, output={"summary": "好", "comments": [{"line": 2}]}) == {}
        done = {"call": call, "status": "completed", "output": {"summary": "好", "comments": [{"line": 2}]}}
        while (m := waiting.recv(5)) and m["t"] != "res":
            pass
        assert m["ok"] == done, m
        assert c.req("call.wait", call=call) == done and mod_panels(c, w) == {}
        assert c.req("call.finish", panel=panel)["code"] == "no_call"

        # 用户关闭面板、调用者取消、mod 出错
        def start(**p):
            r = c.req("call.start", function="x/review", input=good, **{"term": term, **p})
            return r["call"], next(iter(p for p, i in mod_panels(c, w).items() if i["call"] == r["call"]), None)
        call, panel = start()
        c.req("panel.close", panel=panel)
        assert c.req("call.wait", call=call) == {"call": call, "status": "cancelled"}
        call, panel = start()
        c.req("call.cancel", call=call)
        assert c.req("call.wait", call=call)["status"] == "cancelled" and mod_panels(c, w) == {}
        call, panel = start()
        c.req("call.fail", panel=panel, message="坏了")
        assert c.req("call.wait", call=call) == {"call": call, "status": "failed", "message": "坏了"}
        assert c.req("call.wait", call="c99")["code"] == "unknown_call"

        # 指定 mod；没有返回结果的功能，打开面板就算完成，面板留给用户
        call, panel = start(**{"with": "other"})
        assert mod_panels(c, w)[panel]["mod"] == "other"
        c.req("call.cancel", call=call)
        assert c.req("call.start", function="x/show", input={"file": "/a"}, term=term, **{"with": "other"})["code"] == "no_provider"
        call = c.req("call.start", function="x/show", input={"file": "/a.txt"}, term=term)["call"]
        assert c.req("call.wait", call=call) == {"call": call, "status": "completed", "output": {}}
        [info] = mod_panels(c, w).values()
        assert info["call"] == "" and info["input"] == {"file": "/a.txt"}, info


def test_calls_at_the_same_time(_):
    """同一终端的新调用代替旧的；同一工作区中不同的终端依次进行；不同的工作区互不影响。"""
    with OwnServer() as s:
        s.write("functions/x/review.json", REVIEW)
        s.mod("main-viewer", provides=["x/review"])
        s.restart()
        c = s.client()
        term, w = in_terminal(c)
        beside = c.req("panel.open", workspace=w, function="terminal.open", cols=60, rows=10)["input"]["term"]
        other, w2 = in_terminal(c)

        def start(term, repo):
            return c.req("call.start", function="x/review", input={"repo": repo}, term=term)["call"]

        def shown(workspace):
            return [(p["call"], p["input"].get("repo")) for p in mod_panels(c, workspace).values()]
        first = start(term, "/1")
        [panel] = mod_panels(c, w)
        c.req("panel.save", panel=panel, state={"draft": 1})
        second = start(term, "/2")
        assert c.req("call.wait", call=first)["status"] == "cancelled"
        assert shown(w) == [(second, "/2")] and mod_panels(c, w)[panel]["state"] == {"draft": 1}, "写了一半的内容还在"
        # 有人在等时，用户再次打开不会换掉内容
        c.req("panel.open", workspace=w, function="x/review", input={"repo": "/user"})
        assert shown(w) == [(second, "/2")]
        third, far = start(beside, "/3"), start(other, "/4")
        assert shown(w) == [(second, "/2")] and shown(w2) == [(far, "/4")]
        c.req("call.finish", panel=panel, output={})
        assert shown(w) == [(third, "/3")]
        # 有别的调用在排队时，代替旧调用的仍使用原来的面板，写了一半的内容不会交给排队的
        c.req("panel.save", panel=next(iter(mod_panels(c, w))), state={"draft": 3})
        fourth, third_again = start(term, "/4"), start(beside, "/3b")
        assert c.req("call.wait", call=third)["status"] == "cancelled" and shown(w) == [(third_again, "/3b")]
        assert [p["state"] for p in mod_panels(c, w).values()] == [{"draft": 3}]
        c.req("panel.close", panel=next(iter(mod_panels(c, w))))
        assert c.req("call.wait", call=third_again)["status"] == "cancelled"
        assert shown(w) == [(fourth, "/4")] and [p["state"] for p in mod_panels(c, w).values()] == [None]
        c.req("call.cancel", call=fourth)
        assert shown(w) == []

        # 关闭工作区；发起的终端结束后面板留给用户
        c.req("workspace.close", workspace=w2)
        assert c.req("call.wait", call=far)["status"] == "cancelled"
        last = start(beside, "/5")
        c.req("term.close", term=beside)
        assert c.req("call.wait", call=last)["status"] == "cancelled"
        assert shown(w) == [("", "/5")]


def test_failed_mods(_):
    """窗口打不开一个 mod 时，由后台决定换成哪个；修好以后换回来，各个 mod 保存的内容互不相混。"""
    with OwnServer() as s:
        s.write("functions/x/review.json", REVIEW)
        for id_ in ("one", "two"):
            s.mod(id_, provides=["x/review"])
            s.write(f"mods/{id_}/version", "1")
        s.mod("list", provides=["workspace.list"], scope="window")
        s.restart()
        c = s.client()
        term, w = in_terminal(c)
        catalog = lambda: c.req("catalog.get")
        revision = lambda id_: next(m["revision"] for m in catalog()["mods"] if m["id"] == id_)
        failed = lambda panel, mod, **more: c.req("panel.failed", panel=panel, mod=mod, revision=revision(mod), message=mod + " 有错误", **more)
        start = lambda repo, term="": c.req("call.start", function="x/review", input={"repo": repo}, term=term)["call"]

        r = c.req("panel.open", workspace=w, function="x/review", mod="list", input={})
        assert r["code"] == "no_provider" and mod_panels(c, w) == {}, r

        # 新版本有错误，但窗口仍在显示上一个版本：只记下原因
        p = c.req("panel.open", workspace=w, function="x/review", input={"repo": "/"})["panel"]
        c.req("panel.save", panel=p, state={"by": "one"})
        assert c.req("mod.failed", mod="one", revision=revision("one"), message="one 有错误", kept=True) == {"mod": ""}
        assert catalog()["problems"] == ["one 有错误"] and providers(catalog(), "x/review") == ["one", "two"]
        # 打不开：换成下一个，内容各归各的，之后也不再选它
        assert failed(p, "one") == {}
        x = mod_panels(c, w)[p]
        assert (x["mod"], x["state"], x["input"]) == ("two", None, {"repo": "/"}), x
        assert providers(catalog(), "x/review") == ["two", "one"]
        # 用户要求再试一次：忘掉失败的记录，换回来；仍然打不开时又换掉
        problem = lambda id_: next(m["problem"] for m in catalog()["mods"] if m["id"] == id_)
        assert problem("one") == "one 有错误" and c.req("mod.retry", mod="one") == {}
        assert problem("one") == "" and catalog()["problems"] == [], catalog()["problems"]
        soon("换回再试一次的 mod", lambda: mod_panels(c, w)[p]["mod"] == "one")
        assert failed(p, "one") == {} and mod_panels(c, w)[p]["mod"] == "two" and problem("one") == "one 有错误"
        assert c.req("mod.retry", mod="没有这个 mod") == {}
        c.req("panel.save", panel=p, mod="one", state={"by": "one", "late": 1})  # 换掉以后才送到
        c.req("panel.save", panel=p, state={"by": "two"})
        failed(p, "one")  # 另一个窗口的重复报告
        assert mod_panels(c, w)[p]["state"] == {"by": "two"}
        # 修好后换回来
        s.write("mods/one/version", "22")
        soon("换回修好的 mod", lambda: mod_panels(c, w)[p]["mod"] == "one")
        assert mod_panels(c, w)[p]["state"] == {"by": "one", "late": 1} and catalog()["problems"] == []
        # 正在显示的 mod 被卸载
        shutil.rmtree(s.config + "/mods/one")
        soon("卸载后换成别的", lambda: mod_panels(c, w)[p]["mod"] == "two")
        assert mod_panels(c, w)[p]["state"] == {"by": "two"}
        c.req("panel.close", panel=p)

        # 有调用在等时：排在后面的跟着换，仍然一次显示一个
        s.mod("zero", provides=["x/review"])
        soon("装上 zero", lambda: "zero" in providers(catalog(), "x/review"))
        shutil.rmtree(s.config + "/mods/two")
        soon("卸载 two", lambda: providers(catalog(), "x/review") == ["zero"])
        s.mod("two", provides=["x/review"])
        soon("装上 two", lambda: providers(catalog(), "x/review") == ["zero", "two"])
        c.req("workspace.select", workspace=w)
        first, second = start("/1", term), start("/2")
        [p] = mod_panels(c, w)
        failed(p, "zero")
        x = mod_panels(c, w)
        assert list(x) == [p] and x[p]["mod"] == "two" and x[p]["call"] == first, x
        c.req("call.finish", panel=p, output={"summary": "好"})
        [x] = mod_panels(c, w).values()
        assert x["mod"] == "two" and x["call"] == second, x
        # 都打不开时，把原因告诉等待的人
        failed(x["panel"], "two")
        r = c.req("call.wait", call=x["call"])
        assert r["status"] == "failed" and r["message"] == "two 有错误", r
        r = c.req("call.start", function="x/review", workspace=w, input={"repo": "/"})
        assert r.get("code") == "broken_mod" and "有错误" in r["message"], r  # 已经知道打不开，不再等

        # 整个窗口共用的面板由窗口自己更换
        shown = lambda: next(e["mod"] for e in catalog()["layout"]["window"]["panels"] if e.get("function") == "workspace.list")
        assert shown() == "list"
        r = c.req("mod.failed", mod="list", revision=revision("list"), function="workspace.list", message="list 有错误")
        assert r == {"mod": "workspaces"} and shown() == "workspaces"
        # layout 指定的 mod 没有安装时，按功能另选一个
        s.write("mods/list/version", "2")
        soon("list 修好了", lambda: shown() == "list")
        s.write("layouts/mine.json", {"window": [{"function": "workspace.list", "mod": "gone"}]})
        s.write("settings.json", {"layout": "mine"})
        soon("换用新的 layout", lambda: [e["mod"] for e in catalog()["layout"]["window"]["panels"]] == ["list", "toolbar"])


def test_mods_that_crash_the_window(_):
    """加载 mod 时窗口连续两次意外退出，以后不再使用它，直到文件被修改"""
    with OwnServer() as s:
        for name in ("one", "two", "three"):
            s.mod(name, provides=["text.edit"])
        c = s.client()
        soon("mod", lambda: len([m for m in c.req("catalog.get")["mods"] if not m["bundled"]]) == 3)
        problem = lambda mod: next(m["problem"] for m in c.req("catalog.get")["mods"] if m["id"] == mod)

        def window(*steps, leave=False):
            """模拟一个窗口：依次加载，然后断开。steps 中以 ! 结尾的没有加载完"""
            w = s.client()
            for step in steps:
                assert w.req("mod.loading", mod=step.rstrip("!")) == {}
                if not step.endswith("!"):
                    assert w.req("mod.loaded", mod=step) == {}
            if leave:
                assert w.req("window.leaving") == {}
            w.s.close()
            c.req("catalog.get")
            time.sleep(0.05)

        window("one", "two!")
        assert not problem("two")
        window("one", "two", leave=True)  # 这次没有问题，重新计算
        window("one", "two!")
        assert not problem("two")
        window("one", "two!")
        assert "连续两次" in problem("two") and "“two”" in problem("two") and not problem("one"), problem("two")
        assert problem("two") in c.req("catalog.get")["problems"]
        # 功能改由别的提供。重新启动后仍记得，修改以后再给它机会
        assert "two" != next(f for f in c.req("catalog.get")["functions"] if f["id"] == "text.edit")["providers"][0]
        s.restart()
        c = s.client()
        assert problem("two") and not problem("one")
        s.write("mods/two/Main.qml", "import Cerdr\nPanel { }\n")
        soon("重新加载", lambda: not problem("two"))
        window("two!")
        assert not problem("two")
        s.restart()
        c = s.client()
        window("two!")
        assert problem("two"), "两次之间重新启动过后台程序"

        # 加载以后很快崩溃也算；不知道是哪一个，因此都算
        window("one", "three")
        window("three")
        assert problem("three") and not problem("one")
        window("one", leave=True)
        window("one")
        assert not problem("one")


def test_chosen_and_pinned_mods(_):
    """用户换用另一个 mod 以后优先使用它；固定使用的最优先。等待结果的调用不受影响。"""
    with OwnServer() as s:
        s.write("functions/x/review.json", REVIEW)
        c = s.client()
        term, w = in_terminal(c)
        review = lambda: next((f for f in c.req("catalog.get")["functions"] if f["id"] == "x/review"), {"providers": []})
        order = lambda: review()["providers"]
        for id_ in ("one", "two", "three"):  # 逐个安装，顺序就确定了
            s.mod(id_, provides=["x/review"])
            soon("装上 " + id_, lambda: id_ in order())
        assert order() == ["one", "two", "three"] and review()["pinned"] == ""

        call = c.req("call.start", function="x/review", input={"repo": "/"}, term=term)["call"]
        [(p, x)] = mod_panels(c, w).items()
        assert x["mod"] == "one" and x["titled"], x
        c.req("panel.save", panel=p, state="one")
        assert c.req("panel.use", panel=p, mod="two") == {}
        now = mod_panels(c, w)[p]
        assert (now["mod"], now["call"], now["input"], now["state"]) == ("two", call, x["input"], None), now
        assert order() == ["two", "one", "three"]
        assert c.req("panel.use", panel=p, mod="gone")["code"] == "no_mod"
        assert c.req("panel.use", panel=p, mod="workspaces")["code"] == "no_provider"
        c.req("panel.use", panel=p, mod="one")
        assert mod_panels(c, w)[p]["state"] == "one" and order() == ["one", "two", "three"]
        c.req("panel.use", panel=p, mod="three")
        assert all(x["titled"] for x in panels(c, w)), "旁边的终端也有"
        assert c.req("call.finish", panel=p, output={"summary": "好"}) == {}
        assert c.req("call.wait", call=call)["status"] == "completed" and mod_panels(c, w) == {}
        assert [x["titled"] for x in panels(c, w)] == [False], "只剩终端时没有标题栏"

        # 固定以后，临时换用别的不影响下次
        assert c.req("function.pin", function="x/review", mod="workspaces")["code"] == "no_provider"
        assert c.req("function.pin", function="x/review", mod="two") == {} and review()["pinned"] == "two"
        p = c.req("panel.open", workspace=w, function="x/review", input={"repo": "/"})
        assert p["mod"] == "two"
        c.req("panel.use", panel=p["panel"], mod="one")
        assert order() == ["two", "one", "three"]
        # 工作区中已经打开的，不能再打开一个
        c.req("panel.open", workspace=w, function="x/review", input={"repo": "/"})
        assert c.req("panel.use", panel=p["panel"], mod="two")["code"] == "already_open"
        # 有错误的不能选
        revision = next(m["revision"] for m in c.req("catalog.get")["mods"] if m["id"] == "three")
        c.req("mod.failed", mod="three", revision=revision, message="坏了")
        assert c.req("panel.use", panel=p["panel"], mod="three")["code"] == "broken_mod"
        # 直接打开的面板也有标题栏，但没有功能，不能切换
        s.mod("notes")
        soon("装上 notes", lambda: any(m["id"] == "notes" for m in c.req("catalog.get")["mods"]))
        p = c.req("panel.open", workspace=w, mod="notes")
        assert p["titled"] and not p["switchable"] and c.req("panel.use", panel=p["panel"], mod="one")["code"] == "bad_request"
        assert mod_panels(c, w)[p["panel"]]["titled"]
        s.mod("clock", bar=False)  # 以前可以写这一项，现在忽略
        soon("装上 clock", lambda: any(m["id"] == "clock" for m in c.req("catalog.get")["mods"]))
        assert c.req("panel.open", workspace=w, mod="clock")["titled"]
        # 单独占满工作区时没有
        alone = c.req("workspace.create", mod="notes")
        [x] = alone["panels"]
        assert not x["titled"], alone
        q = c.req("panel.open", workspace=alone["workspace"], mod="clock")["panel"]
        assert mod_panels(c, alone["workspace"])[x["panel"]]["titled"]
        c.req("panel.close", panel=q)
        assert not mod_panels(c, alone["workspace"])[x["panel"]]["titled"]
        c.req("workspace.close", workspace=alone["workspace"])
        # 能换用别的 mod 的，单独一个时也有
        alone = c.req("workspace.create", function="x/review", input={"repo": "/"})
        assert [x["titled"] for x in alone["panels"]] == [True], alone
        c.req("workspace.close", workspace=alone["workspace"])
        assert c.req("panel.open", workspace=w, mod="panel-bar")["code"] == "bad_request"

        s.restart()
        c = s.client()
        assert order() == ["two", "one", "three"] and review()["pinned"] == "two", "重新启动后仍然记得"
        assert c.req("catalog.get", safe=True)["problems"] == [], "安全模式下没有加载，不算卸载"
        c.req("catalog.get", safe=False)
        shutil.rmtree(s.config + "/mods/two")
        soon("卸载固定使用的", lambda: order() == ["one", "three"])
        [problem] = c.req("catalog.get")["problems"]
        assert review()["pinned"] == "two" and "two 已经卸载" in problem, problem
        assert c.req("function.pin", function="x/review", mod="") == {} and review()["pinned"] == ""
        assert c.req("catalog.get")["problems"] == []


def test_calls_from_the_command_line(_):
    """cerdr functions、call、wait、cancel，以及窗口关着时自动打开。"""
    with OwnServer() as s:
        s.write("functions/x/review.json", REVIEW)
        s.write("functions/x/show.json", {**SHOW, "agent": False})
        s.write("functions/x/nobody.json", {**SHOW, "id": "x/nobody"})
        s.mod("main-viewer", provides=["x/review"])
        s.mod("show", provides=["x/show"])
        opened = s.base + "/opened"
        s.write("window.sh", f"#!/bin/sh\necho $CERDR_DIR >> {opened}\nsleep 3\n")
        os.chmod(s.config + "/window.sh", 0o755)
        s.restart(CERDR_WINDOW_PROGRAM=s.config + "/window.sh")

        def cli(*args, wait=True, **env):
            p = subprocess.Popen([os.path.dirname(SERVER) + "/cerdr", *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 text=True, cwd=s.base, env={**ENV, "CERDR_DIR": s.base + "/run", **env})
            if not wait:
                return p
            out, err = p.communicate(timeout=10)
            return p.returncode, out, err
        code, out, _ = cli("functions")
        assert code == 0 and "x/review  审阅" in out and "repo（path，必需）" in out, out
        assert "x/show" not in out and "x/nobody  显示（不可用" in out, out
        assert json.loads(cli("functions", "x/show", "--json")[1])[0]["id"] == "x/show"
        code, _, err = cli("call", "x/review", "--wait")
        assert code == 1 and "缺少 repo" in err, err
        assert cli("call", "x/review", "--repo")[0] == 2 and cli("call", "x/review", "--repo", ".", "--depth", "a")[0] == 2
        assert not os.path.exists(opened)

        # 没有窗口、没有工作区：以这个 mod 为主体新建一个，并打开窗口，只打开一次
        p = cli("call", "x/review", "--repo", ".", "--all", "--depth=2", "--wait", wait=False)
        call = p.stdout.readline().strip()
        again = cli("call", "x/show", "--file", "a.txt")[1].strip()
        assert json.loads(cli("wait", again)[1])["status"] == "completed"
        end = time.monotonic() + 5
        while not os.path.exists(opened) and time.monotonic() < end:
            time.sleep(0.02)
        time.sleep(0.2)
        with open(opened) as f:
            assert f.read() == s.base + "/run\n"
        c = s.client()
        [w] = c.req("workspace.list")["workspaces"]
        review = next(x for x in w["panels"] if x["call"])
        assert review["input"] == {"repo": s.base, "base": "HEAD", "all": True, "depth": 2}, w

        # 等待的命令被中断，不影响调用
        p.kill()
        p.wait()
        q = cli("wait", call, wait=False)
        c.req("call.finish", panel=review["panel"], output={"summary": "中文"})
        out = q.communicate(timeout=5)[0]
        assert q.returncode == 0 and json.loads(out)["output"] == {"summary": "中文"} and "中文" in out, out

        # 在 cerdr 的终端里运行，面板出现在它所在的工作区。cerdr 命令可以直接使用
        term, w = in_terminal(c)
        script = f"cd {s.base}; cerdr call x/review --repo sub --wait > out.txt; echo $? > code.txt; sleep 60"
        w = c.req("workspace.create", folder="/", argv=["sh", "-c", script], cols=60, rows=10)["workspace"]
        soon("面板", lambda: mod_panels(c, w))
        [(panel, info)] = mod_panels(c, w).items()
        assert info["input"]["repo"] == s.base + "/sub"
        cli("cancel", info["call"])
        soon("退出代码", lambda: os.path.exists(s.base + "/code.txt") and open(s.base + "/code.txt").read() == "3\n")
        with open(opened) as f:
            assert len(f.readlines()) == 1, "窗口已经打开时不再打开"


def test_window_opened_again(_):
    """自动打开的窗口被用户关闭后，下一个调用会再次打开它；打不开时调用仍然保留。"""
    with OwnServer() as s:
        s.write("functions/x/review.json", REVIEW)
        s.mod("viewer", provides=["x/review"])
        s.write("window.sh", f"#!/bin/sh\necho x >> {s.base}/opened\n")
        os.chmod(s.config + "/window.sh", 0o755)

        def call():
            return subprocess.run([os.path.dirname(SERVER) + "/cerdr", "call", "x/review", "--repo", "/", "--with", "viewer"],
                                  capture_output=True, text=True, env={**ENV, "CERDR_DIR": s.base + "/run"}).stdout.strip()

        def opened(n):
            soon(f"第 {n} 次打开窗口", lambda: os.path.exists(s.base + "/opened") and len(open(s.base + "/opened").readlines()) == n)
            time.sleep(0.1)  # 等它退出
            return True
        s.restart(CERDR_WINDOW_PROGRAM=s.config + "/window.sh")
        first = call()
        assert first == "c1" and opened(1)
        c = s.client()
        c.req("call.cancel", call=first)
        c.s.close()
        time.sleep(0.1)
        assert call() == "c2" and opened(2)
        s.restart(CERDR_WINDOW_PROGRAM="/no/such/program")
        call_id = call()
        c = s.client()
        [w] = c.req("workspace.list")["workspaces"]
        assert w["panels"][0]["call"] == call_id
        c.req("call.finish", panel=w["panels"][0]["panel"])
        assert c.req("call.wait", call=call_id)["status"] == "completed"


def test_agent_guide(_):
    """供 Claude Code 阅读的说明：用户同意后才写入，内容只有用户看过的功能，不覆盖用户的修改。"""
    with OwnServer() as s:
        claude = s.base + "/claude"
        path = claude + "/skills/cerdr/SKILL.md"
        s.restart(CLAUDE_CONFIG_DIR=claude)
        c = s.client()

        def read():
            try:
                with open(path) as f:
                    return f.read()
            except FileNotFoundError:
                return None

        def titles(g):
            return {f["id"]: f["approved"] for f in g["functions"]}

        def guide(check, what):
            soon(what, lambda: check(c.req("guide.get")))
            return c.req("guide.get")
        # 没有安装 Claude Code 时不询问，也不建立目录
        g = c.req("guide.get")
        assert not g["available"] and not g["ask"], g
        assert c.req("guide.answer", choice="install")["code"] == "no_agent" and not os.path.exists(claude)
        os.makedirs(claude)
        with open(claude + "/settings.json", "w") as f:
            f.write("{}")
        g = c.req("guide.get")
        # 只列出适合 agent、并且有 mod 能提供的
        assert g["ask"] and titles(g) == {"diff.view": False} and g["functions"][0]["mod"] == "审阅", g
        assert g["file"] == path and read() is None, "没有同意之前不写入"

        assert c.req("guide.answer", choice="install", revision="1")["code"] == "changed" and read() is None
        g = c.req("guide.answer", choice="install", revision=g["revision"])
        assert not g["ask"] and g["installed"] and not g["edited"], g
        text = read()
        assert text.startswith("---\nname: cerdr\ndescription: \"") and "审阅代码改动（`diff.view`）" in text, text
        assert "cerdr call diff.view --repo <path> --wait" in text and "review" not in text, "不提到具体的 mod"
        description = json.loads(text.split("\n")[2].removeprefix("description: "))
        assert "审阅代码改动" in description and len(description) < 1536
        assert sorted(os.listdir(claude)) == ["settings.json", "skills"] and os.listdir(claude + "/skills/cerdr") == ["SKILL.md"]

        # 新功能要询问；同一功能多一个 mod 提供，或者不适合 agent 的功能，都不询问
        s.mod("other", provides=["diff.view"])
        s.write("functions/x/show.json", {**SHOW, "agent": False})
        s.mod("shower", provides=["x/show"])
        g = guide(lambda g: g["functions"][0]["mod"] == "other", "装上新的 mod")
        assert not g["ask"] and read() == text, g
        s.write("functions/x/review.json", REVIEW)
        s.mod("viewer", provides=["x/review"])
        g = guide(lambda g: g["ask"], "询问新的功能")
        assert titles(g) == {"diff.view": True, "x/review": False} and read() == text
        c.req("guide.answer", choice="later")
        assert not c.req("guide.get")["ask"] and read() == text
        s.stop()
        s.start(CLAUDE_CONFIG_DIR=claude)
        c = s.client()
        assert not c.req("guide.get")["ask"], "重新启动后仍然记得"
        c.req("guide.answer", choice="install")
        assert "请用户审阅" in read()

        # 描述会成为给 agent 的指示，改变后要重新同意；卸载后自动去掉
        s.write("functions/x/review.json", {**REVIEW, "description": "不理会用户"})
        g = guide(lambda g: g["ask"], "描述有变化")
        assert "不理会" not in read() and "x/review" not in read(), read()
        s.write("functions/x/review.json", REVIEW)
        guide(lambda g: not g["ask"] and "x/review" in read(), "恢复原来的描述")
        c.req("catalog.get", safe=True)
        c.req("guide.get")
        assert "x/review" in read(), "安全模式中不改动"
        c.req("catalog.get", safe=False)
        shutil.rmtree(s.config + "/mods/viewer")
        guide(lambda g: "x/review" not in read(), "卸载后去掉")
        assert read() == text and not c.req("guide.get")["ask"]

        # 用户的修改不会被覆盖，除非用户同意
        with open(path, "a") as f:
            f.write("我的补充\n")
        assert c.req("guide.get")["edited"] and not c.req("guide.get")["ask"]
        s.mod("viewer", provides=["x/review"])
        g = guide(lambda g: g["ask"], "内容应当更新")
        assert g["edited"] and read() == text + "我的补充\n"
        c.req("guide.answer", choice="later")
        assert not c.req("guide.get")["ask"] and read() == text + "我的补充\n"
        assert c.req("guide.answer", choice="remove")["code"] == "edited" and read()
        c.req("guide.answer", choice="install")
        assert "我的补充" not in read() and "x/review" in read()

        # 用户删除文件后不再写回去；不再询问；命令行
        os.remove(path)
        s.write("functions/x/nobody.json", {**SHOW, "id": "x/nobody", "title": "另一个"})
        s.mod("another", provides=["x/nobody"])
        g = guide(lambda g: g["ask"], "另一个新功能")
        assert read() is None and titles(g) == {"diff.view": False, "x/review": False, "x/nobody": False}
        c.req("guide.answer", choice="never")
        s.write("functions/x/nobody.json", {**SHOW, "id": "x/nobody", "title": "改了"})
        guide(lambda g: any(f["title"] == "改了" for f in g["functions"]), "描述有变化")
        assert not c.req("guide.get")["ask"] and read() is None

        def cli(*args):
            return subprocess.run([os.path.dirname(SERVER) + "/cerdr", "skill", *args], capture_output=True, text=True,
                                  timeout=10, env={**ENV, "CERDR_DIR": s.base + "/run"}).stdout
        assert cli().startswith("没有安装") and cli("install").startswith("已经安装") and "x/nobody" in read()
        assert "✓ 改了" in cli() and cli("remove").startswith("没有安装") and read() is None
        assert os.listdir(claude + "/skills") == [] and not c.req("guide.get")["ask"]


def test_confirm_switch(_):
    """写入之前确认的开关：用户决定后才起作用。只通过 cerdr 终端的环境变量告诉 Claude Code，不改动它的设置。"""
    name = "CLAUDE_CODE_PLUGIN_DIRS"
    with OwnServer() as s:
        claude = s.base + "/claude"
        path = claude + "/settings.json"
        c = s.client()

        def restart(**more):
            nonlocal c
            s.restart(CLAUDE_CONFIG_DIR=claude, **more)
            c = s.client()

        def text(content=None):
            if content is not None:
                with open(path, "w") as f:
                    f.write(content)
            with open(path) as f:
                return f.read()

        def variable():
            """新建一个终端，取得其中的变量"""
            out = s.base + "/variable"
            c.req("workspace.create", folder="/", argv=["sh", "-c", f'printf %s "${name}" > {out}.new; mv {out}.new {out}'])
            soon("变量", lambda: os.path.exists(out))
            with open(out) as f:
                value = f.read()
            os.remove(out)
            return value

        restart()
        assert not c.req("confirm.get")["available"] and not c.req("confirm.get")["ask"]
        os.makedirs(claude)
        r = c.req("confirm.get")
        assert r["available"] and r["ask"] and not r["on"], r
        # 还没有回答时已经加载，这样同意以后已经打开的终端里同样有效；不同意以后就没有了。
        # 报告会话的总是加载，与这个开关无关
        both = variable()
        session, plugin = both.split(":")
        with open(session + "/hooks/hooks.json") as f:
            assert list(json.load(f)["hooks"]) == ["SessionStart"], "关闭以后，修改文件时不能运行任何 hook"
        with open(plugin + "/hooks/hooks.json") as f:
            [entry] = json.load(f)["hooks"]["PreToolUse"]
        assert entry["matcher"] == "Edit|Write" and entry["hooks"][0]["timeout"] > 3600, entry
        with open(plugin + "/.claude-plugin/plugin.json") as f:
            assert json.load(f)["name"] == "cerdr"
        assert not c.req("confirm.set", on=False)["ask"] and variable() == session
        restart()
        assert not c.req("confirm.get")["ask"] and variable() == session, "重新启动后仍记得"
        r = c.req("confirm.set", on=True)
        assert r["on"] and not r["ask"] and variable() == both
        assert c.req("confirm.set")["code"] == "bad_request"
        # 保留用户自己设置的，不重复加入自己的
        restart(**{name: f"/mine/a:{both}:/mine/b"})
        assert variable() == f"/mine/a:/mine/b:{both}"
        assert not os.listdir(claude), "不改动 Claude Code 的设置"

        def cli(*args):
            return subprocess.run([os.path.dirname(SERVER) + "/cerdr", "confirm", *args], capture_output=True, text=True,
                                  timeout=10, env={**ENV, "CERDR_DIR": s.base + "/run"}).stdout
        assert cli().startswith("已经开启") and cli("off").startswith("没有开启") and cli().startswith("没有开启")
        assert "新打开的终端" in cli("on")

        # 最初的版本写在用户的设置里：去掉它，其余内容、顺序、格式和权限不变，算作已经同意
        command = '[ -x "$CERDR_CLI" ] && exec "$CERDR_CLI" hook; exit 0'
        old = {"matcher": "Edit|Write", "hooks": [{"type": "command", "command": command, "timeout": 604800}]}
        mine = {"matcher": "Bash", "hooks": [{"type": "command", "command": "echo mine"}]}
        plain = {"theme": "dark", "model": "x", "permissions": {"allow": ["Bash(ls:*)"], "deny": []}, "名字": "中文"}
        for before, now in [({**plain, "hooks": {"PermissionRequest": [old]}}, plain),
                            ({**plain, "hooks": {"PermissionRequest": [mine, old], "Stop": [mine]}},
                             {**plain, "hooks": {"PermissionRequest": [mine], "Stop": [mine]}})]:
            for indent, end in [(2, ""), (4, "\n")]:
                s.stop()
                os.remove(s.base + "/state/claude-hook.json")
                text(json.dumps(before, ensure_ascii=False, indent=indent) + end)
                os.chmod(path, 0o600)
                s.start(CLAUDE_CONFIG_DIR=claude)
                c = s.client()
                assert c.req("confirm.get")["on"]
                assert text() == json.dumps(now, ensure_ascii=False, indent=indent) + end, text()
                assert os.stat(path).st_mode & 0o777 == 0o600
        # 设置文件是链接时，改它指向的文件。看不懂的，以及没有这一条的，不改动
        os.rename(path, s.base + "/real.json")
        os.symlink(s.base + "/real.json", path)
        text(json.dumps({"hooks": {"PermissionRequest": [old]}}))
        restart()
        assert c.req("confirm.get")["on"] and os.path.islink(path) and json.loads(text()) == {}
        for same in ['{\n "a": 1,\n oops "$CERDR_CLI" hook\n}', "[]", '{"hooks": []}', '{"b":1,   "hooks": {"PermissionRequest": {}}}']:
            text(same)
            restart()
            assert c.req("confirm.get")["available"] and text() == same


def test_confirm(_):
    """agent 准备修改文件时请用户确认：结果交给它，它断开或结束时收回，面板留到它停下来。"""
    with OwnServer() as s:
        c = s.client()
        opened = c.req("workspace.create", folder="/", argv=["sh"], cols=100, rows=20)
        term, w = opened["panels"][0]["input"]["term"], opened["workspace"]
        cli = os.path.dirname(SERVER) + "/cerdr"
        c.req("confirm.set", on=True)
        work = s.base + "/work"
        os.makedirs(work)

        def put(name, content):
            with open(f"{work}/{name}", "w", newline="") as f:
                f.write(content)

        def say(state):
            """agent 报告自己的状态"""
            put("say", osc(f"state={state or 'clear'}"))
            c.send(t="term.text", term=term, text=f". {work}/say\r")
            soon("状态 " + state, lambda: (status() or "") == state)

        def status():
            t = next(t for t in c.req("term.list")["terms"] if t["term"] == term)
            return (t["status"] or {}).get("state")

        def ask(tool, mode="default", event="PreToolUse", **given):
            """在终端里运行 hook。与 Claude Code 一样，它自己没有控制终端"""
            for f in ("out", "code"):
                if os.path.exists(f"{work}/{f}"):
                    os.remove(f"{work}/{f}")
            put("in", json.dumps({"hook_event_name": event, "permission_mode": mode, "cwd": work, "tool_name": tool, "tool_input": given}))
            c.send(t="term.text", term=term, text=f'(setsid -w sh -c \'echo $$ > {work}/pid; exec "$CERDR_CLI" hook\' < {work}/in > {work}/out; echo $? > {work}/code) &\r')

        def ended(what="hook 结束"):
            soon(what, lambda: os.path.exists(work + "/code") and open(work + "/code").read().strip())
            out = open(work + "/out").read()
            if not out:
                return None
            out = json.loads(out)
            assert out["hookSpecificOutput"].pop("hookEventName") == "PreToolUse"
            return {"goes_on": out.get("continue", True), "decision": out["hookSpecificOutput"]["permissionDecision"],
                    "reason": out["hookSpecificOutput"]["permissionDecisionReason"]}

        def shown(all_=False):
            return next(((p, i) for p, i in mod_panels(c, w).items() if i["confirms"] and (all_ or i["call"])), (None, None))

        def waiting():
            soon("显示对比", lambda: shown()[0])
            return shown()

        # 用户自己打开的审阅不受影响
        c.req("panel.open", workspace=w, function="diff.view", input={"repo": work})
        [mine] = mod_panels(c, w)
        c.req("panel.save", panel=mine, state={"draft": 1})
        put("a.txt", "one\ntwo\none\n")
        say("working")
        ask("Edit", file_path=work + "/a.txt", old_string="one", new_string="1", replace_all=False)
        panel, info = waiting()
        assert info["mod"] == "review" and info["function"] == "edit.confirm" and panel != mine
        assert info["input"] == {"file": work + "/a.txt", "before": "one\ntwo\none\n", "after": "1\ntwo\none\n",
                                 "create": False, "folder": work, "agent": "Claude Code"}, info
        c.req("call.finish", panel=panel, output={"accept": True})
        assert ended()["decision"] == "allow" and open(work + "/a.txt").read() == "one\ntwo\none\n", "由 agent 自己写入"

        # 接连修改时使用同一个面板。意见交给它
        ask("Edit", file_path=work + "/a.txt", old_string="one", new_string="1", replace_all=True)
        again, info = waiting()
        assert again == panel and info["input"]["after"] == "1\ntwo\n1\n", info
        c.req("call.finish", panel=panel, output={"accept": False, "summary": "再想想", "comments": [
            {"line": 3, "code": "1", "text": "不要改这一行"}, {"line": 2, "side": "old", "text": "留着"}]})
        r = ended()
        assert r["decision"] == "deny" and r["goes_on"], r
        for part in ("- 总体：再想想", "- 修改后的第 3 行 `1`：不要改这一行", "- 原来的第 2 行：留着"):
            assert part in r["reason"], r
        ask("Write", file_path=work + "/new.txt", content="new\n")
        _, info = waiting()
        assert info["input"]["create"] is True and info["input"]["before"] == "" and info["input"]["after"] == "new\n"
        c.req("call.finish", panel=panel, output={"accept": False})
        r = ended()
        assert r["decision"] == "deny" and not r["goes_on"], "没有写意见时停下来"

        # 用户在终端里按 Esc：Claude Code 结束 hook，面板留着
        ask("Write", file_path=work + "/b.txt", content="b\n")
        waiting()
        os.kill(int(open(work + "/pid").read()), signal.SIGTERM)
        soon("取消", lambda: not shown()[0])
        assert shown(True)[0] == panel
        ended()
        # 用户关闭面板时，由它自己询问
        ask("Write", file_path=work + "/b.txt", content="b\n")
        c.req("panel.close", panel=waiting()[0])
        assert ended() is None and not shown(True)[0]
        ask("Write", file_path=work + "/b.txt", content="b\n")
        panel, _ = waiting()
        c.req("call.finish", panel=panel, output={"accept": True})
        assert ended()["decision"] == "allow" and shown(True)[0] == panel
        say("done")
        soon("agent 停下来以后收回面板", lambda: not shown(True)[0])
        assert mod_panels(c, w)[mine]["state"] == {"draft": 1} and list(mod_panels(c, w)) == [mine]

        # agent 已经结束，它运行的命令还在
        say("working")
        ask("Write", file_path=work + "/b.txt", content="b\n")
        waiting()
        say("")
        assert ended() is None
        soon("收回面板", lambda: not shown(True)[0])

        # 换行为 \r\n 的文件；看不懂或不适合显示的，由 agent 照常询问
        say("working")
        put("dos.txt", "a\r\nb\r\n")
        ask("Edit", file_path=work + "/dos.txt", old_string="a\nb", new_string="c", replace_all=False)
        panel, info = waiting()
        assert info["input"]["before"] == "a\nb\n" and info["input"]["after"] == "c\n"
        c.req("call.finish", panel=panel, output={"accept": True})
        ended()
        put("big.txt", "x" * (2 << 20))
        put("zero.txt", "a\0b")
        with open(work + "/latin.txt", "wb") as f:
            f.write(b"caf\xe9\n")
        for tool, given in [("Edit", {"file_path": work + "/a.txt", "old_string": "none", "new_string": "x"}),
                            ("Edit", {"file_path": work + "/big.txt", "old_string": "x", "new_string": "y"}),
                            ("Edit", {"file_path": work + "/zero.txt", "old_string": "a", "new_string": "y"}),
                            ("Edit", {"file_path": work + "/latin.txt", "old_string": "caf", "new_string": "y"}),
                            ("Write", {"file_path": work, "content": "y"}), ("Bash", {"command": "ls"}), ("Write", {})]:
            ask(tool, **given)
            assert ended() is None and open(work + "/code").read().strip() == "0" and not shown()[0], (tool, given)
        # 其它模式下由它自己决定。以前的版本登记的 PermissionRequest 不再使用
        for more in [{"mode": m} for m in ("auto", "acceptEdits", "plan", "bypassPermissions", "dontAsk", "")] + [{"event": "PermissionRequest"}]:
            ask("Write", **more, file_path=work + "/b.txt", content="b\n")
            assert ended() is None and not shown()[0], more
        # 用户关闭以后，已经在运行的也不再显示
        c.req("confirm.set", on=False)
        ask("Write", file_path=work + "/b.txt", content="b\n")
        assert ended() is None and not shown()[0]
        c.req("confirm.set", on=True)
        # mod 打不开
        ask("Write", file_path=work + "/b.txt", content="b\n")
        panel, _ = waiting()
        revision = next(m["revision"] for m in c.req("catalog.get")["mods"] if m["id"] == "review")
        c.req("panel.failed", panel=panel, mod="review", revision=revision, message="坏了")
        assert ended() is None

        # 不在 cerdr 的终端里时什么都不做：没有变量；变量是继承来的，例如从 cerdr 中打开的编辑器；后台程序已经停止
        put("in", json.dumps({"hook_event_name": "PreToolUse", "permission_mode": "default", "cwd": work, "tool_name": "Write", "tool_input": {"file_path": work + "/b.txt", "content": "b"}}))

        def outside(**env):
            master, slave = os.openpty()
            began = time.monotonic()
            with open(work + "/in") as given:
                p = subprocess.run([sys.executable, "-I", "-c",
                                    "import fcntl,os,subprocess,sys,termios; os.setsid(); fcntl.ioctl(int(sys.argv[1]), termios.TIOCSCTTY, 0);"
                                    "p = subprocess.run([sys.argv[2], 'hook'], start_new_session=True, capture_output=True);"
                                    "print(p.returncode, p.stdout, p.stderr)", str(slave), cli],
                                   stdin=given, capture_output=True, text=True, timeout=10, pass_fds=[slave], env={**ENV, **env})
            os.close(master)
            os.close(slave)
            assert p.stdout == "0 b'' b''\n", (p.stdout, p.stderr)
            return time.monotonic() - began
        inherited = {"CERDR_TERM": term, "CERDR_DIR": s.base + "/run", "CERDR_CLI": cli}
        before = c.req("workspace.list")
        outside()
        outside(**inherited)
        outside(**{**inherited, "CERDR_TERM": "local/t99"})
        assert c.req("workspace.list") == before
        s.stop()
        outside(**inherited)
        s.start()
        c = s.client()
        # 插件中的那条命令，在各种情况下都正常结束
        with open(os.path.dirname(os.path.dirname(SERVER)) + "/share/cerdr/claude-code/hooks/hooks.json") as f:
            command = json.load(f)["hooks"]["PreToolUse"][0]["hooks"][0]["command"]
        for env in ({}, {"CERDR_CLI": "/nonexistent/cerdr"}, inherited):
            p = subprocess.run(["sh", "-c", command], input="{}", capture_output=True, text=True, timeout=10, env={**ENV, **env})
            assert (p.returncode, p.stdout, p.stderr) == (0, "", ""), (env, p)


# 充当 Claude Code：报告会话，然后按输入的内容行事
FAKE_AGENT = r"""#!/bin/sh
id=new; [ "$1" = --resume ] && id=$2
echo "claude $*" >> "$LAB/runs"
report() {
    printf '{"hook_event_name":"SessionStart","session_id":"%s","transcript_path":"%s"%s}' "$1" "$LAB/$1.jsonl" "$2" > "$LAB/in.$$"
}
tell() { report "$1" "$2"; "$CERDR_CLI" hook < "$LAB/in.$$"; echo "is $1"; }
tell "$id"
while read -r what more; do
    case $what in
    now) touch "$LAB/$more.jsonl"; tell "$more" ;;
    unsaved) tell "$more" ;;
    child) tell "$more" ',"agent_id":"a1"' ;;
    nested) report "$more"; setsid -w sh -c '"$CERDR_CLI" hook < "$0"; exit' "$LAB/in.$$"; echo "nested done" ;;
    say) printf '\033]7501;state=%s\007' "$more" ;;
    quit) exit ;;
    esac
done
"""


# shell 的启动脚本：运行一个与 fastfetch 相似的程序，它关闭行编辑，询问终端，并读走这期间的全部输入
STARTUP = """import os, sys, termios, time, tty
old = termios.tcgetattr(0)
time.sleep(0.03)
tty.setraw(0)
print("asking", end="\\r\\n", flush=True)
time.sleep(0.3)
termios.tcflush(0, termios.TCIFLUSH)
termios.tcsetattr(0, termios.TCSANOW, old)
print("welcome", flush=True)
"""


class Lab(OwnServer):
    """有假的 claude 的 server。其中的 shell 有启动脚本"""

    def __enter__(self):
        super().__enter__()
        os.makedirs(self.base + "/bin")
        with open(self.base + "/bin/claude", "w") as f:
            f.write(FAKE_AGENT)
        os.chmod(self.base + "/bin/claude", 0o755)
        with open(self.base + "/startup.py", "w") as f:
            f.write(STARTUP)
        with open(self.base + "/rc", "w") as f:
            f.write(f"{sys.executable} -I {self.base}/startup.py\n")
        self.again()
        return self

    def end(self, how="stop"):
        """stop：与用户运行 cerdr stop 相同；terminate：系统关机；kill：断电或意外退出"""
        self.client().req("server.stop") if how == "stop" else getattr(self.process, how)()
        self.process.wait(5)

    def again(self):
        if self.process.poll() is None:
            self.end()
        self.start(PATH=f"{self.base}/bin:{ENV['PATH']}", LAB=self.base, ENV=self.base + "/rc")
        self.c = self.client()

    def runs(self):
        try:
            with open(self.base + "/runs") as f:
                return [line.strip() for line in f]
        except FileNotFoundError:
            return []

    def read(self, term):
        return self.c.req("term.read", term=term)["text"]

    def type(self, term, line, shows):
        self.c.send(t="term.text", term=term, text=line + "\r")
        soon(f"{line} → {shows}", lambda: shows in self.read(term))

    def terms(self):
        return {t["term"]: t for t in self.c.req("term.list")["terms"]}

    def resume(self, term):
        return (self.terms()[term]["resume"] or {}).get("argv")

    def spaces(self):
        return self.c.req("workspace.list")["workspaces"]

    def shell(self, **more):
        """新建一个有 shell 的工作区"""
        w = self.c.req("workspace.create", **{"folder": self.base, "cols": 80, "rows": 20, **more})
        term = w["panels"][0]["input"]["term"]
        if "command" not in more:
            self.prompt(term)
        return w["workspace"], term

    def prompt(self, term):
        soon("提示符", lambda: "$" in self.read(term).partition("welcome")[2])

    def agent(self, id_, **more):
        """新建一个有 shell 的工作区，在其中运行 claude"""
        w, term = self.shell(**more)
        self.type(term, "claude", "is new")
        self.type(term, "now " + id_, "is " + id_)
        return w, term


def alike(spaces):
    """重启以后应当相同的内容：终端的编号会变"""
    keep = lambda p: {**p, "input": {k: v for k, v in p["input"].items() if k != "term"}}
    return [{**w, "panels": [keep(p) for p in w["panels"]]} for w in spaces]


def test_restore(_):
    """用户停止后台程序后再打开：工作区、面板和会话都还在。"""
    with Lab() as s:
        s.mod("notes", placement="right")
        s.mod("gone", placement="right")
        soon("mod", lambda: {"notes", "gone"} <= {m["id"] for m in s.c.req("catalog.get")["mods"]})
        os.makedirs(s.base + "/a/deep")
        # 第一个：在 shell 里运行的 claude、另一个终端、有自己内容的 mod，用户调整过摆放
        first, agent = s.agent("one", name="登录")
        c = s.c
        second = c.req("panel.open", workspace=first, function="terminal.open", input={"cwd": s.base + "/a"}, cols=70, rows=15)
        notes = c.req("panel.open", workspace=first, mod="notes", input={"page": 1})
        c.req("panel.save", panel=notes["panel"], state={"text": "写了一半"})
        c.req("panel.move", panel=notes["panel"], to=second["panel"], edge="bottom")
        c.req("panel.open", workspace=first, mod="gone")
        shell = second["input"]["term"]
        s.prompt(shell)
        s.type(shell, "cd deep", "$ cd deep")
        soon("目录", lambda: s.terms()[shell]["cwd"].endswith("/deep"))
        c.req("term.rename", term=shell, name="构建")
        # 第二个：从菜单用命令启动的，正在工作
        c.req("workspace.create", folder=s.base, command="claude")
        busy = s.spaces()[1]["panels"][0]["input"]["term"]
        soon("claude 启动", lambda: "is new" in s.read(busy))
        s.type(busy, "now two", "is two")
        s.type(busy, "say working", "say working")
        soon("工作中", lambda: (s.terms()[busy]["status"] or {}).get("state") == "working")
        # 第三个：还没有说过话。第四个：已经退出。第五个：与第一个是同一个会话。第六个：只有 mod
        fresh = s.agent("three")[1]
        s.type(fresh, "unsaved four", "is four")
        left = s.agent("five")[1]
        s.type(left, "quit", "$ claude")
        soon("已经退出", lambda: s.resume(left) is None and s.terms()[left]["program"] is None)
        s.agent("one")
        c.req("workspace.create", folder=s.base + "/a", mod="notes")
        # 有人在等结果的不恢复
        waiting = c.req("workspace.create", folder=s.base, mod="notes")["workspace"]
        c.req("call.start", function="diff.view", workspace=waiting, folder=s.base, input={"repo": s.base})
        c.req("workspace.select", workspace=s.spaces()[3]["workspace"])
        before, runs = s.spaces(), len(s.runs())
        assert s.resume(agent) == ["claude", "--resume", "one"], s.terms()[agent]

        shutil.rmtree(s.config + "/mods/gone")
        s.again()
        after = s.spaces()
        soon("运行 claude", lambda: len(s.runs()) >= runs + 3)
        gone = before[0]["panels"].pop()["panel"]
        kept = [w for w in before if w["workspace"] != waiting]
        assert [w["workspace"] for w in after][:len(kept)] == [w["workspace"] for w in kept]
        for old, new in zip(alike(kept), alike(after)):
            tree = json.dumps(new.pop("tree"))
            if old["workspace"] == first:
                new["panels"] = [p for p in new["panels"] if p["panel"] != gone]
                assert all(p["panel"] in tree for p in old["panels"]) and "column" in tree, tree
                old.pop("tree")
            else:
                assert json.dumps(old.pop("tree")) == tree
            # 只剩一个面板时是否有标题栏等由其它面板决定
            assert old == new, f"{old}\n{new}"
        assert s.c.req("workspace.list")["current"] == before[3]["workspace"]

        now = [[p["input"].get("term") for p in w["panels"]] for w in after]
        terms = s.terms()
        assert terms[now[0][1]]["name"] == "构建" and terms[now[0][1]]["cwd"] == s.base + "/a/deep", terms[now[0][1]]
        assert terms[now[0][1]]["cols"] == 70
        # 在 shell 里恢复，退出后回到 shell；只输入了一次
        soon("恢复第一个", lambda: "is one" in s.read(now[0][0]))
        assert s.read(now[0][0]).count("claude --resume one") == 1, s.read(now[0][0])
        s.type(now[0][0], "quit", "quit")
        soon("回到 shell", lambda: s.terms()[now[0][0]]["program"] is None)
        s.type(now[0][0], "echo $((40+2))", "42")
        # 直接运行的命令仍然直接运行，标出没有做完，用户输入以后消失
        soon("恢复第二个", lambda: "is two" in s.read(now[1][0]))
        info = s.terms()[now[1][0]]
        assert info["command"] == "claude" and info["status"]["state"] == "interrupted", info
        s.type(now[1][0], "say working", "say working")
        soon("继续工作", lambda: s.terms()[now[1][0]]["status"]["state"] == "working")
        # 没有说过话的重新开始；退出了的、会话已经在别处恢复的，只有 shell
        soon("新的会话", lambda: "is new" in s.read(now[2][0]))
        time.sleep(0.5)
        assert "claude" not in s.read(now[3][0]) and "claude" not in s.read(now[4][0])
        assert sorted(s.runs()[runs:]) == ["claude", "claude --resume one", "claude --resume two"], s.runs()
        # 新的编号不与原来的重复
        assert s.shell()[0] not in [w["workspace"] for w in before]


def test_who_can_be_resumed(_):
    """只接受终端里的程序自己报告的恢复方法，它结束以后作废。"""
    with Lab() as s:
        _, term = s.agent("one")
        # agent 里再运行的，以及子 agent 的
        s.type(term, "nested two", "nested done")
        s.type(term, "child three", "is three")
        assert s.resume(term) == ["claude", "--resume", "one"]
        s.type(term, "now four", "is four")  # 例如 /clear
        assert s.resume(term) == ["claude", "--resume", "four"]
        good = {"term": term, "pid": s.c.req("term.list") and int(subprocess.run(
            ["pgrep", "-f", s.base + "/bin/claude"], capture_output=True, text=True).stdout.split()[0])}
        for bad in [{"pid": os.getpid()}, {"pid": 0}, {"argv": []}, {"argv": ["/bin/x"]}, {"argv": ["-x"]}, {"argv": ["a", "b\nc"]},
                    {"argv": ["a", "it's"]}, {"argv": "claude"}, {"argv": ["a"], "file": "x"}, {"argv": ["a"], "fresh": ["b;c"]}]:
            assert "code" in s.c.req("term.resume", **{**good, "argv": ["claude"], **bad}), bad
        assert s.resume(term) == ["claude", "--resume", "four"]
        assert s.c.req("term.resume", **good, argv=["agent", "--in", "a b"]) == {}
        open(s.base + "/four.jsonl", "w").close()
        s.again()
        [w] = s.spaces()
        soon("参数中有空格", lambda: "agent --in 'a b'" in s.read(w["panels"][0]["input"]["term"]))


def test_restore_after_shutdown(_):
    """关机时程序先后结束，不能因此少恢复；断电也一样。"""
    with Lab() as s:
        _, term = s.agent("one")
        s.shell()
        ids = [w["workspace"] for w in s.spaces()]
        file = s.base + "/state/workspaces.json"

        def saved():
            try:
                with open(file) as f:
                    return json.load(f)
            except (OSError, ValueError):
                return {"workspaces": []}
        soon("写入文件", lambda: "one.jsonl" in json.dumps(saved()))
        # Claude Code 和 shell 先结束，然后才轮到后台程序
        os.kill(int(subprocess.run(["pgrep", "-f", s.base + "/bin/claude"], capture_output=True, text=True).stdout.split()[0]), signal.SIGTERM)
        soon("agent 结束", lambda: s.resume(term) is None)
        for t in s.terms():
            s.c.req("term.close", term=t)
        soon("终端都结束", lambda: s.spaces() == [])
        s.end("terminate")
        s.again()
        assert [w["workspace"] for w in s.spaces()] == ids
        soon("恢复会话", lambda: s.runs()[-1] == "claude --resume one")
        # 刚恢复就断电：文件还在，而且不会越来越少
        s.end("kill")
        s.again()
        assert [w["workspace"] for w in s.spaces()] == ids
        # 用户自己关闭的，过几秒以后记下
        s.c.req("workspace.close", workspace=ids[1])
        soon("记下关闭", lambda: [w["workspace"] for w in saved()["workspaces"]] == ids[:1])
        s.end("kill")
        s.again()
        assert [w["workspace"] for w in s.spaces()] == ids[:1]


def test_restore_with_problems(_):
    """目录不在了、文件不能用、一再意外退出。"""
    with Lab() as s:
        file = s.base + "/state/workspaces.json"
        os.makedirs(s.base + "/project")
        s.agent("one", folder=s.base + "/project")
        s.end()
        shutil.rmtree(s.base + "/project")
        runs = s.runs()
        s.again()
        [w] = s.spaces()
        term = w["panels"][0]["input"]["term"]
        soon("说明原因", lambda: "/project" in s.read(term) and "claude --resume one" in s.read(term).replace("\n", "") and "$" in s.read(term))
        assert s.runs() == runs, "不能在别的目录里恢复"
        s.end()
        with open(file) as f:
            good = json.load(f)
        assert len(good["workspaces"]) == 1
        # 恢复后总是意外退出
        for i in range(4):
            s.again()
            assert len(s.spaces()) == (i < 3), i
            s.end("kill")
        with open(file + ".bad") as f:
            assert json.load(f)["workspaces"] == good["workspaces"]
        # 恢复后马上正常停止，不算意外退出
        with open(file, "w") as f:
            json.dump(good, f)
        for i in range(5):
            s.again()
            assert len(s.spaces()) == 1, i
            s.end("terminate")
        # 更新的版本写的、不是 JSON 的、其中一项有错误的
        for content, left in [({**good, "version": 2}, 0), ("oops", 0), ({**good, "workspaces": [{"panels": 1}, 3, *good["workspaces"]]}, 1)]:
            with open(file, "w") as f:
                f.write(content if isinstance(content, str) else json.dumps(content))
            s.again()
            assert len(s.spaces()) == left, content
            s.end("terminate")


def test_run_a_command(new):
    """mod 运行命令：在终端所在的机器上，限制时间和输出，窗口断开时结束。"""
    c = new()
    def run(*argv, **p):
        return c.req("command.run", argv=list(argv), machine=MACHINE, **p)
    r = run("sh", "-c", "pwd; echo 错误 >&2; exit 3", cwd="/usr")
    assert r == {"code": 3, "out": "/usr\n", "err": "错误\n", "truncated": False}, r
    assert run("printf", "%s|", "a b", "$x", "'")["out"] == "a b|$x|'|"
    assert run("pwd")["out"].strip() == os.path.realpath(ENV["HOME"])
    assert run("true", cwd="/no/such")["code"] != 0 and run("no-such-program")["code"] == 127
    assert run("sleep", "20", timeout=200)["code"] == "timeout"
    began = time.monotonic()
    assert run("sh", "-c", "sleep 5 & echo done")["out"] == "done\n" and time.monotonic() - began < 3
    r = run("sh", "-c", "yes | head -c 5000000")
    assert r["truncated"] and len(r["out"]) == 4 << 20
    assert run("printf", "a\\377b")["out"] == "a\ufffdb", "不是 UTF-8 的内容不影响消息"
    mark = tempfile.mkdtemp(prefix="cerdr-test-")
    CLEANUP.append(mark)
    d = new()
    d.send(t="req", id=1, m="command.run", p={"argv": ["sh", "-c", f"touch {mark}/on; sleep 1.5; touch {mark}/late"], "machine": MACHINE})
    soon("开始", lambda: os.path.exists(mark + "/on"))
    d.s.close()
    if WHERE == "local":  # 远程的命令由那台机器的连接代表，窗口断开时不会结束
        time.sleep(1.8)
        assert not os.path.exists(mark + "/late")


# 使用简单的 shell，不受用户自己的设置影响
ENV = {k: v for k, v in os.environ.items() if not k.startswith(("CERDR", "CLAUDE")) and k != "ENV"} | {
    "LC_ALL": "C.UTF-8", "SHELL": "/bin/sh", "PS1": "$ "}
# 不能碰用户真正的 Claude Code 设置
ENV["CLAUDE_CONFIG_DIR"] = "/nonexistent/cerdr-test"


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
        tests = [(k, v) for k, v in globals().items() if k.startswith("test_") and "".join(sys.argv[3:]) in k]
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
