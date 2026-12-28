"""agent 做完或者需要用户时的声音。用法见 protocol_lab.py，播放的程序是假的，只记下文件。"""
import json, os, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import ENV, HERE, MACHINE, SERVER, OwnServer, main, panels, soon

# 按收到的每一行报告状态
AGENT = r"""while read -r state; do printf '\033]7501;state=%s\007' "$state"; echo "now $state"; done"""
REVIEW = {"id": "x/review", "version": 1, "title": "审阅", "description": "审阅", "agent": True,
          "input": {"repo": {"type": "path", "required": True}}, "output": {"verdict": {"type": "string"}}}
TOGETHER = 0.25  # 这段时间里的几件事只响一次


class Player(OwnServer):
    """记下播放了哪些声音的 server。remote 方式下终端在另一台机器上，声音仍由这一台播放"""

    def start(self, **more):
        self.played = self.base + "/played"
        if MACHINE != "local":
            link = [sys.executable, "-I", HERE + "/delay_relay.py", "20", SERVER, "--stdio", "--dir", self.base + "/far"]
            self.more = ["--machine", "fake=" + json.dumps(link)]
        super().start(PLAYED=self.played, **more)

    def __exit__(self, *_):
        if MACHINE != "local":
            subprocess.run([os.path.dirname(SERVER) + "/cerdr", "stop"], env={**ENV, "CERDR_DIR": self.base + "/far"},
                           capture_output=True)
        super().__exit__()

    def sounds(self):
        try:
            with open(self.played) as f:
                return [os.path.basename(line.strip()) for line in f]
        except FileNotFoundError:
            return []

    def agent(self):
        """打开一个假的 agent，返回让它改变状态的函数"""
        c = self.client()
        term = c.open("sh", "-c", AGENT)

        def say(state):
            c.to("text", text=state + "\r")
            c.until(state, lambda: c.info().get("term") == term and c.state() in (state, "idle" if state == "done" else state))
        say.client = c
        return say

    def heard(self, *names):
        """到现在为止播放过的正好是这些"""
        soon(f"播放 {names}，实际是 {self.sounds()}", lambda: len(self.sounds()) >= len(names))
        time.sleep(TOGETHER + 0.15)
        assert self.sounds() == list(names), self.sounds()


def test_states(_):
    """做完和需要用户时声音不同，其余的状态不响"""
    with Player() as s:
        say = s.agent()
        say("working")
        say("done")
        s.heard("done.wav")
        say("working")
        say("blocked")
        s.heard("done.wav", "blocked.wav")
        say("blocked")  # 没有变化
        say("working")
        say("error")
        s.heard("done.wav", "blocked.wav", "blocked.wav")
        say("idle")  # 出错以后变成空闲，不是做完
        say.client.to("text", text="\a\r")  # 终端响铃，默认不出声
        s.heard("done.wav", "blocked.wav", "blocked.wav")


def test_together(_):
    """几乎同时发生的只响一次，用最要紧的"""
    with Player() as s:
        agents = [s.agent() for _ in range(3)]
        for say in agents:
            say("working")
        for say, state in zip(agents, ("done", "blocked", "done")):
            say.client.to("text", text=state + "\r")
        s.heard("blocked.wav")


def test_looking(_):
    """用户正看着并且刚刚操作过，不响；看着别处时响"""
    if MACHINE != "local":
        return  # 只知道本机的终端有没有人在看
    with Player() as s:
        say = s.agent()
        say.client.to("focus", focused=True)
        for state in ("working", "done", "working", "blocked"):
            say(state)
        s.heard()
        say.client.to("focus", focused=False)
        say("working")
        say("done")
        s.heard("done.wav")


def test_away(_):
    """窗口停在这个终端，但是用户有一阵没有操作，可能已经走开"""
    if MACHINE != "local":
        return
    with Player() as s:
        c = s.client()
        c.open("sh", "-c", r"printf '\033]7501;state=working\007'; sleep 31; printf '\033]7501;state=idle\007'; sleep 9")
        c.to("focus", focused=True)
        soon("做完的声音", lambda: s.sounds() == ["done.wav"], 40)


def test_choice(_):
    """用户的设置优先，其次是 layout，最后是自带的"""
    with Player() as s:
        say = s.agent()

        def done(*names):
            say("working")
            say("done")
            s.heard(*names)

        def catalog(**more):
            return say.client.req("catalog.get", **more)

        def use(settings, sounds):
            s.write("settings.json", settings)
            soon("读取设置", lambda: catalog()["settings"].get("sounds") == sounds and catalog()["layout"]["id"] == settings.get("layout", "main"))
        for name in ("layouts/a.wav", "own/b.wav"):
            s.write(name, "x")
        s.write("layouts/loud.json", {"sounds": {"done": "a.wav", "blocked": False}})
        use({"layout": "loud"}, None)
        done("a.wav")
        say("blocked")
        s.heard("a.wav")
        # 只写了一种时，其余的仍由 layout 决定
        use({"layout": "loud", "sounds": {"done": "own/b.wav"}}, {"done": "own/b.wav"})
        done("a.wav", "b.wav")
        say("blocked")
        s.heard("a.wav", "b.wav")
        use({"layout": "loud", "sounds": {"blocked": True}}, {"blocked": True})
        say("working")
        say("blocked")
        s.heard("a.wav", "b.wav", "blocked.wav")
        use({"layout": "loud", "sounds": False}, False)
        done("a.wav", "b.wav", "blocked.wav")
        # 文件不存在时说明，改用下一级的
        use({"layout": "loud", "sounds": {"done": "none.wav"}}, {"done": "none.wav"})
        [problem] = catalog()["problems"]
        assert "settings.json" in problem and "none.wav" in problem, problem
        done("a.wav", "b.wav", "blocked.wav", "a.wav")
        # 另存为别的 layout 时，声音还在
        assert say.client.req("layout.save", name="我的") == {"layout": "我的"}
        with open(s.config + "/layouts/我的.json") as f:
            assert json.load(f)["sounds"] == {"done": s.config + "/layouts/a.wav", "blocked": False}


def test_calls(_):
    """agent 请用户审阅时，它自己仍在工作，也要响；同一件事只响一次"""
    with Player() as s:
        s.write("functions/x/review.json", REVIEW)
        s.mod("viewer", provides=["x/review"])
        c = s.client()
        soon("读取 mod", lambda: any(m["id"] == "viewer" for m in c.req("catalog.get")["mods"]))
        w = c.req("workspace.create", folder="/", argv=["sleep", "60"], cols=60, rows=10)
        term = w["panels"][0]["input"]["term"]

        def ask():
            r = c.req("call.start", function="x/review", input={"repo": "/"}, term=term)
            assert r.get("call"), r
            return r["call"], next(p["panel"] for p in panels(c, w["workspace"]) if p["call"] == r["call"])
        _, panel = ask()
        s.heard("blocked.wav")
        c.req("workspace.rename", workspace=w["workspace"], name="改名")  # 别的变化不响
        s.heard("blocked.wav")
        # 用户刚做完一件，就在跟前，紧接着的下一件不用再提醒
        c.req("call.finish", panel=panel, output={})
        ask()
        s.heard("blocked.wav")


def test_cancelled(_):
    """agent 自己取消了，不能说明用户在跟前，下一件仍然响"""
    with Player() as s:
        s.write("functions/x/review.json", REVIEW)
        s.mod("viewer", provides=["x/review"])
        c = s.client()
        soon("读取 mod", lambda: any(m["id"] == "viewer" for m in c.req("catalog.get")["mods"]))
        w = c.req("workspace.create", folder="/", argv=["sleep", "60"], cols=60, rows=10)
        ask = lambda: c.req("call.start", function="x/review", input={"repo": "/"}, term=w["panels"][0]["input"]["term"])["call"]
        first = ask()
        s.heard("blocked.wav")
        c.req("call.cancel", call=first)
        ask()
        s.heard("blocked.wav", "blocked.wav")


def test_players(_):
    """第一个播放程序不能用时换下一个；都不能用时说明原因，以后能用了再去掉"""
    with Player() as s:
        tools = s.base + "/tools"
        os.makedirs(tools)

        def tool(name, script):
            with open(f"{tools}/{name}", "w") as f:
                f.write("#!/bin/sh\n" + script)
            os.chmod(f"{tools}/{name}", 0o755)
        for name in ("sh", "sleep"):
            os.symlink("/bin/" + name, f"{tools}/{name}")
        tool("pw-play", "exit 1\n")
        s.restart(PATH=tools)
        say = s.agent()

        def done():
            say("working")
            say("done")
        problems = lambda: say.client.req("catalog.get")["problems"]
        done()
        soon("说明没有能用的", lambda: any("不能播放声音" in p for p in problems()))
        tool("ffplay", f'for last; do :; done; echo "$last" >> {s.played}\n')
        done()
        s.heard("done.wav")
        assert problems() == [], problems()


main(globals())
