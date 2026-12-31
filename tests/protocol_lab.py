"""协议测试的公共部分：启动 server、收发消息、假的 Claude Code，以及依次运行一个文件中的测试。

各个测试文件的用法相同：<文件> <cerdr-server> <local|remote> [名字中含有的词]
remote：第二个 server 充当另一台机器，中间加入延迟。两种方式运行相同的测试。
"""
import atexit, concurrent.futures, json, os, shutil, socket, subprocess, sys, tempfile, time, traceback

SERVER, WHERE = os.path.abspath(sys.argv[1]), sys.argv[2]
HERE = os.path.dirname(os.path.abspath(__file__))
MACHINE = "local" if WHERE == "local" else "fake"
# 自带的编辑器，没有下载 Monaco 时没有
EDITOR = {"editor"} & set(os.listdir(os.path.dirname(SERVER) + "/../share/cerdr/mods"))
CLEANUP = []  # server 停止后才能删除的目录

# 使用简单的 shell，不受用户自己的设置影响
ENV = {k: v for k, v in os.environ.items() if not k.startswith(("CERDR", "CLAUDE")) and k != "ENV"} | {
    "LC_ALL": "C.UTF-8", "LANGUAGE": "zh",  # 检查的是中文的提示，与电脑用什么语言无关
    "SHELL": "/bin/sh", "PS1": "$ "}
# 不能碰用户真正的 Claude Code 设置
ENV["CLAUDE_CONFIG_DIR"] = "/nonexistent/cerdr-test"

# 测试不能真的出声：用假的 pw-play 代替，它把要播放的文件记在 PLAYED 中
SILENT = tempfile.mkdtemp(prefix="cerdr-test-")
atexit.register(shutil.rmtree, SILENT, ignore_errors=True)
with open(SILENT + "/pw-play", "w") as f:
    f.write('#!/bin/sh\n[ -z "$PLAYED" ] || echo "$1" >> "$PLAYED"\n')
os.chmod(SILENT + "/pw-play", 0o755)
ENV["PATH"] = SILENT + ":" + ENV["PATH"]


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


def soon(what, cond, timeout=10):
    """等待文件等不会带来消息的变化。Client.until 只在收到消息后重新检查"""
    end = time.monotonic() + timeout
    while not cond():
        assert time.monotonic() < end, f"等不到：{what}"
        time.sleep(0.02)


def panels(client, workspace):
    """工作区中的面板，工作区已关闭时为 None"""
    found = [w for w in client.req("workspace.list")["workspaces"] if w["workspace"] == workspace]
    return found[0]["panels"] if found else None


def mod_panels(c, workspace):
    w = next((w for w in c.req("workspace.list")["workspaces"] if w["workspace"] == workspace), {"panels": []})
    return {p["panel"]: p for p in w["panels"] if p["mod"] != "terminal"}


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


def in_terminal(c, **more):
    """新建一个有终端的工作区，返回终端和工作区"""
    w = c.req("workspace.create", folder="/", argv=["sleep", "60"], cols=60, rows=10, **more)
    return w["panels"][0]["input"]["term"], w["workspace"]


class Repo:
    """一个 git 仓库，已经有一次提交"""

    def __init__(self, folder):
        self.folder = os.path.realpath(folder)
        os.makedirs(self.folder)
        self.git("init", "-q", "-b", "main")
        self.write("src/a.txt", "a\n")
        self.commit()

    def git(self, *args, cwd=None):
        env = {**ENV, "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_NOSYSTEM": "1"}
        for who in ("AUTHOR", "COMMITTER"):
            env |= {f"GIT_{who}_NAME": "test", f"GIT_{who}_EMAIL": "test@example.com"}
        r = subprocess.run(["git", *args], cwd=cwd or self.folder, env=env, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        return r.stdout.strip()

    def write(self, path, text=""):
        full = f"{self.folder}/{path}"
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "w") as f:
            f.write(text)

    def commit(self):
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "一次提交")


class OwnServer:
    """使用单独设置的 server，测试 mod、功能和 layout 时不影响其它测试"""
    through = []  # 通过另一个程序启动 server
    more = []     # server 的其它参数

    def __enter__(self):
        self.base = tempfile.mkdtemp(prefix="cerdr-test-")
        self.config = self.base + "/config"
        self.start()
        return self

    def start(self, **more):
        env = {**ENV, "CERDR_CONFIG_DIR": self.config, "CERDR_STATE_DIR": self.base + "/state", **more}
        self.process = subprocess.Popen([*self.through, SERVER, "--dir", self.base + "/run", *self.more], env=env)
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


# 充当 Claude Code：报告会话，然后按输入的内容行事
FAKE_AGENT = r"""#!/bin/sh
id=new; source=startup; [ "$1" = --resume ] && id=$2 && source=resume
echo "claude $*" >> "$LAB/runs"
report() {
    printf '{"hook_event_name":"SessionStart","source":"%s","session_id":"%s","transcript_path":"%s"%s}' "$source" "$1" "$LAB/$1.jsonl" "$2" > "$LAB/in.$$"
}
tell() { report "$1" "$2"; "$CERDR_CLI" hook < "$LAB/in.$$"; echo "is $1"; }
tell "$id"
while read -r what more; do
    case $what in
    now) touch "$LAB/$more.jsonl"; tell "$more" ;;
    unsaved) tell "$more" ;;
    child) tell "$more" ',"agent_id":"a1"' ;;
    nested) report "$more"; setsid -w sh -c '"$CERDR_CLI" hook < "$0"; exit' "$LAB/in.$$"; echo "nested done" ;;
    sub) printf '{"hook_event_name":"SubagentStart","session_id":"x","agent_id":"a1","cwd":"%s"}' "$more" > "$LAB/in.$$"
         echo "sub [$(cd "$more" && "$CERDR_CLI" hook < "$LAB/in.$$" 2>&1)] $more" ;;
    used) printf '{"type":"assistant","message":{"model":"m","usage":{"input_tokens":2,"cache_creation_input_tokens":300,"cache_read_input_tokens":%s}}}\n{"type":"assistant","isSidechain":true,"message":{"model":"m","usage":{"input_tokens":1}}}\n{"type":"user","message":{}}\n' "$more" >> "$LAB/log.jsonl"
          for from in '' ',"agent_id":"a1"'; do
              printf '{"hook_event_name":"PostToolBatch","model":"claude-opus-5-6","effort":{"level":"medium"},"transcript_path":"%s"%s}' "$LAB/log.jsonl" "$from" > "$LAB/in.$$"
              "$CERDR_CLI" hook < "$LAB/in.$$" > "$LAB/out.$$" 2>&1  # 不能写在 $() 里，否则上级是另一个进程
              echo "used [$(cat "$LAB/out.$$")] $more"
          done ;;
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


def main(names):
    """运行一个文件中的测试，names 是它的 globals()"""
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
        tests = [(k, v) for k, v in names.items() if k.startswith("test_") and "".join(sys.argv[3:]) in k]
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
