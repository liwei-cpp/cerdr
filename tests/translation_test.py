"""界面的语言：名称和说明用哪种语言，译文从哪里来，见 docs/translation.md。用法见 protocol_lab.py。"""
import json, os, re, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import ENV, MACHINE, SERVER, OwnServer, main, mod_panels, soon

HAN = re.compile(r"[\u3000-\u303f\u3400-\u9fff\uff00-\uffef]")  # 汉字和中文标点


def mod(c, name):
    return next((m for m in c.req("catalog.get")["mods"] if m["id"] == name), None)


def problems(s, c):
    return [p.replace(s.config + "/", "") for p in c.req("catalog.get")["problems"]]


def test_language(_):
    """启动时跟随系统，设置优先；之后由最近打开的窗口决定"""
    with OwnServer() as s:
        c = s.client()
        assert mod(c, "review")["title"] == "审阅" and mod(c, "review")["texts"] == {}, "原文就是中文"
        r = c.req("catalog.get", language="en")
        titles = {m["id"]: m["title"] for m in r["mods"]}
        assert titles["review"] == "Review" and titles["terminal"] == "Terminal"
        assert mod(c, "review")["texts"]["放弃"] == "Discard", "不写时不改变"
        functions = {f["id"]: f for f in r["functions"]}
        assert functions["diff.view"]["title"] == "Review code changes"
        assert functions["diff.view"]["output"]["comments"]["fields"]["text"]["description"] == "The user's comment"
        assert r["controls"]["title"] == "Shared controls" and r["layouts"][0]["title"] == "Default"
        assert r["settings"]["newMenu"] == [{"title": "Terminal"}]
        assert {m["id"]: m["title"] for m in c.req("catalog.get", language="de")["mods"]}["review"] == "Review", "没有德语的，用英文的"
        for wrong in ("../x", "", "ENGLISH"):
            assert {m["id"]: m["title"] for m in c.req("catalog.get", language=wrong)["mods"]}["review"] == "Review", "不是语言的编号，不改变"
        assert {m["id"]: m["title"] for m in c.req("catalog.get", language="zh")["mods"]}["review"] == "审阅"
    with OwnServer() as s:
        for system, settings, want in (("en_US.UTF-8", "{}", "Review"), ("zh_CN:en", "{}", "审阅"), ("C", "{}", "Review"),
                                       ("en", '{ "language": "zh" }', "审阅"), ("zh", '{ "language": "en" } // 说明', "Review")):
            s.write("settings.json", settings)
            s.restart(LANGUAGE=system)
            assert mod(s.client(), "review")["title"] == want, (system, settings)


def test_own_texts(_):
    """mod、功能和 layout 自己的译文"""
    with OwnServer() as s:
        c = s.client()
        s.mod("mine", title="我的", description="能干什么", options={"size": {"type": "int", "default": 1, "description": "大小"}},
              provides=["mine.go"], languages=[{"id": "x", "extensions": [".x"], "server": ["x"], "needs": ["y"], "unbuilt": "还没有编译"}])
        go = {"id": "mine.go", "version": 1, "title": "去", "description": "去那里", "input": {"title": {"type": "string", "description": "标题"}}}
        s.write("mods/mine/functions/mine.go.json", go)
        s.write("layouts/one.json", {"title": "第一个"})
        s.write("layouts/two/layout.json", {"title": "第二个"})
        soon("读到了", lambda: mod(c, "mine") and len(c.req("catalog.get")["layouts"]) == 3)
        c.req("catalog.get", language="en")
        assert mod(c, "mine")["title"] == "我的", "没有译文时是原文"
        first = mod(c, "mine")["revision"]
        s.write("mods/mine/i18n/en.json", {"我的": "Mine", "能干什么": "What it does", "大小": "Size", "去": "Go", "标题": "Title", "还没有编译": "Not built"})
        s.write("layouts/i18n/en.json", {"第一个": "First"})
        s.write("layouts/two/i18n/en.json", {"第二个": "Second"})
        soon("换成译文", lambda: mod(c, "mine")["title"] == "Mine" and {l["title"] for l in c.req("catalog.get")["layouts"]} == {"Default", "First", "Second"})
        m, f = mod(c, "mine"), next(f for f in c.req("catalog.get")["functions"] if f["id"] == "mine.go")
        assert m["description"] == "What it does" and m["revision"] != first, "界面要重新加载"
        assert c.req("catalog.get")["languages"][0]["unbuilt"] == "Not built"
        assert (f["title"], f["description"], f["input"]["title"]["description"]) == ("Go", "去那里", "Title")
        assert not problems(s, c), problems(s, c)

        # 两个 mod 写着同样的功能，只有一个有译文，不算不同
        s.mod("other", provides=["mine.go"])
        s.write("mods/other/functions/mine.go.json", go)
        soon("装好另一个", lambda: mod(c, "other"))
        assert not problems(s, c), problems(s, c)

        # 写错时说明，其余的照常
        s.write("mods/mine/i18n/en.json", {"我的": "Mine", "大小": 3})
        soon("说明写错了", lambda: any("mods/mine/i18n/en.json" in p and "大小" in p for p in problems(s, c)))
        assert mod(c, "mine")["title"] == "Mine"
        s.write("mods/mine/i18n/en.json", "{ 1 }")
        soon("说明语法错误", lambda: any("mods/mine/i18n/en.json" in p and "Syntax error" in p for p in problems(s, c)))
        assert mod(c, "mine")["title"] == "我的"


def test_setting(_):
    with OwnServer() as s:
        c = s.client()
        assert c.req("settings.set", name="language", value="en") == {}
        r = c.req("catalog.get")
        assert r["settings"]["language"] == "en" and mod(c, "review")["title"] == "审阅", "重新打开窗口后生效"
        for wrong in ("English", "e", 3, ["en"]):
            assert c.req("settings.set", name="language", value=wrong)["code"] == "bad_request", wrong
        assert c.req("settings.set", name="language", value=None) == {} and "language" not in c.req("catalog.get")["settings"]
        s.write("settings.json", '{ "language": "English" }')
        soon("说明写错了", lambda: any("English" in p and "例如 en" in p for p in problems(s, c)))
        assert "language" not in c.req("catalog.get")["settings"]


def test_messages(new):
    """后台程序的提示：换语言以后立即改变，另一台机器上的也是"""
    c = new()
    asked = [("file.read", {"path": "a"}, "path should be an absolute path"), ("file.read", {"path": "/nothing"}, "There is no such file: /nothing"),
             ("worktree.look", {"folder": "/nothing"}, "There is no such folder: /nothing"), ("term.read", {"term": MACHINE + "/t999"}, "There is no terminal ")]

    def answers():
        return [c.req(m, machine=MACHINE, **p)["message"] for m, p, _ in asked]
    before = answers()
    assert all(HAN.search(a) for a in before), before
    for language in ("en", "de"):  # 没有德语的，用英文的
        c.req("catalog.get", language=language)
        now = answers()
        assert all(a.startswith(want) and not HAN.search(a) for a, (*_, want) in zip(now, asked)), now
        assert c.req("call.start", function="x/none", input={})["message"].startswith("There is no function x/none")
        c.req("catalog.get", language="zh")
        assert answers() == before, "换回来"


def test_problems(_):
    """设置文件写错时的提示"""
    with OwnServer() as s:
        c = s.client()
        c.req("catalog.get", language="en")
        s.write("settings.json", {"theme": {"terminalColours": [], "accent": 3}, "layuot": "x", "terminalFont": "x", "newMenu": [{"title": "T", "mod": "none"}]})
        s.write("triggers.json", [{"on": {"key": "Q"}, "call": "diff.view"}])
        s.mod("bad", options={"a": {"type": "int"}}, parts={"row": {"like": "none"}})
        s.write("mods/worse/mod.json", "{ 1 }")
        soon("读到了", lambda: len(problems(s, c)) > 4)
        for p in problems(s, c):
            assert not HAN.search(p), p
        all_ = "\n".join(problems(s, c))
        for part in ("settings.json: Unknown name layuot. Did you mean layout?", "Syntax error near line 1", "\"T\" in newMenu: no mod named none is installed"):
            assert part in all_, all_
        c.req("catalog.get", language="zh")
        assert all(HAN.search(p) for p in problems(s, c)), problems(s, c)


def test_command_line(_):
    """命令行，以及交给 Claude Code 的回答"""
    with OwnServer() as s:
        os.mkdir(s.base + "/claude")
        s.restart(LANGUAGE="en", CLAUDE_CONFIG_DIR=s.base + "/claude")
        c = s.client()

        def cli(*args, **env):
            r = subprocess.run([os.path.dirname(SERVER) + "/cerdr", *args], capture_output=True, text=True, timeout=10,
                               env={**ENV, "CERDR_DIR": s.base + "/run", "CERDR_CONFIG_DIR": s.config, "LANGUAGE": "en", **env})
            return r.stdout + r.stderr
        for args, want in ((["help"], "Usage: cerdr [command]"), (["functions"], "diff.view"), (["functions", "none"], "There is no function none"),
                           (["call"], "The name of the function is missing"), (["call", "diff.view", "x"], "Unknown argument x"),
                           (["agent"], "Usage: cerdr agent"), (["skill"], "Not installed. Installing it writes "), (["confirm"], "Off"),
                           (["confirm", "on"], "Turned on"), (["skill", "install"], "Review code changes (diff.view)"), (["styles"], "layout: main ("), (["read", "local/t99"], "There is no terminal"),
                           (["wait"], "Usage: cerdr wait <call id>")):
            out = cli(*args)
            assert want in out and not HAN.search(out), (args, out)
        assert "用法：cerdr [命令]" in cli("help", LANGUAGE="zh") and "用法" in cli("help", LANGUAGE="zh_CN.UTF-8:en")
        s.write("settings.json", {"language": "zh"})
        assert "用法" in cli("help"), "设置优先"
        s.write("settings.json", {})
        r = subprocess.run([SERVER, "--help"], capture_output=True, text=True, env={**ENV, "CERDR_CONFIG_DIR": s.config, "LANGUAGE": "en"})
        assert "Usage: cerdr-server" in r.stdout + r.stderr and not HAN.search(r.stdout + r.stderr), r

        opened = c.req("workspace.create", folder="/", argv=["sh"], cols=100, rows=20)
        term, w = opened["panels"][0]["input"]["term"], opened["workspace"]
        for name, content in (("a.txt", "one\n"), ("in", json.dumps({
                "hook_event_name": "PreToolUse", "permission_mode": "default", "cwd": s.base, "tool_name": "Edit",
                "tool_input": {"file_path": s.base + "/a.txt", "old_string": "one", "new_string": "1", "replace_all": False}}))):
            with open(f"{s.base}/{name}", "w") as f:
                f.write(content)
        c.send(t="term.text", term=term, text=f'printenv CLAUDE_CODE_PLUGIN_DIRS > {s.base}/plugins; "$CERDR_CLI" hook < {s.base}/in > {s.base}/out; echo > {s.base}/ended\r')
        soon("显示对比", lambda: any(p["call"] for p in mod_panels(c, w).values()))
        c.req("call.finish", panel=next(iter(mod_panels(c, w))), output={"accept": False, "summary": "why", "comments": [
            {"line": 1, "code": "1", "text": "no"}, {"line": 1, "side": "old", "text": "keep"}]})
        soon("hook 结束", lambda: os.path.exists(s.base + "/ended"))
        with open(s.base + "/plugins") as f:
            assert [d.split("/share/cerdr/")[1] for d in f.read().split(":")] == ["en/claude-code-session", "en/claude-code\n"]
        with open(s.base + "/out") as f:
            reason = json.load(f)["hookSpecificOutput"]["permissionDecisionReason"]
        assert reason.endswith("submit it again:\n- Overall: why\n- Changed line 1 `1`: no\n- Original line 1: keep"), reason


def test_guides(_):
    """写给 agent 的说明：做样式的规则。登记给 Claude Code 的见 protocol_test 的 test_agent_guide"""
    with OwnServer() as s:
        c = s.client()
        file = s.config + "/styles/CLAUDE.md"

        def start(language, **more):
            c.req("catalog.get", language=language)
            r = c.req("style.start", mods=["review"], **more)
            with open(file) as f, open(f"{s.config}/styles/{r['job']}") as job:
                return r, f.read(), json.load(job)
        r, chinese, _ = start("zh", fresh=True)
        assert chinese.startswith("<!-- cerdr: 由 cerdr 写入") and "# 为 cerdr 的 mod 做样式" in chinese
        for fresh in (True, False):
            r, english, job = start("en", fresh=fresh)
            assert english.startswith("<!-- cerdr: Written by cerdr") and "# Making styles for cerdr's mods" in english and not HAN.search(english)
            assert r["message"].startswith("First read CLAUDE.md and .jobs/") and r["command"].count("'") == 6 and not HAN.search(r["command"]), r
            assert job["fields"]["fill"]["description"] == "Background color. Can be transparent" and not HAN.search(json.dumps(job["fields"], ensure_ascii=False))
        assert start("zh")[1] == chinese, "另一种语言写的也能换掉"
        s.write("styles/CLAUDE.md", "mine")
        assert start("en")[1] == "mine"


if __name__ == "__main__":
    main(globals())
