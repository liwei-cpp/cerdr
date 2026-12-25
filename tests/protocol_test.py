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
        assert c.req("term.rename", term=c.term, name="登录\n页面")["name"] == "登录 页面"
        c.until("名字", lambda: c.info()["name"] == "登录 页面")
    finally:
        shutil.rmtree(base)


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


def main():
    base = tempfile.mkdtemp(prefix="cerdr-test-")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("CERDR", "CLAUDE"))}
    env["LC_ALL"] = "C.UTF-8"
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
