"""界面的语言：名称和说明用哪种语言，译文从哪里来，见 docs/translation.md。用法见 protocol_lab.py。"""
import os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, main, soon


def mod(c, name):
    return next((m for m in c.req("catalog.get")["mods"] if m["id"] == name), None)


def problems(s, c):
    return [p.replace(s.config + "/", "") for p in c.req("catalog.get")["problems"]]


def test_language(_):
    """启动时跟随系统，设置优先；之后由最近打开的窗口决定"""
    with OwnServer() as s:
        c = s.client()
        assert mod(c, "note")["title"] == "笔记" and mod(c, "note")["texts"] == {}, "原文就是中文"
        r = c.req("catalog.get", language="en")
        titles = {m["id"]: m["title"] for m in r["mods"]}
        assert titles["note"] == "Note" and titles["terminal"] == "Terminal"
        assert mod(c, "note")["texts"]["加粗"] == "Bold", "不写时不改变"
        functions = {f["id"]: f for f in r["functions"]}
        assert functions["diff.view"]["title"] == "Review code changes"
        assert functions["diff.view"]["output"]["comments"]["fields"]["text"]["description"] == "The user's comment"
        assert r["controls"]["title"] == "Shared controls" and r["layouts"][0]["title"] == "Default"
        assert r["settings"]["newMenu"] == [{"title": "Terminal"}]
        assert next(l for l in r["languages"] if l["id"] == "cpp")["unbuilt"].startswith("compile_commands.json was not found")
        assert {m["id"]: m["title"] for m in c.req("catalog.get", language="de")["mods"]}["note"] == "Note", "没有德语的，用英文的"
        for wrong in ("../x", "", "ENGLISH"):
            assert {m["id"]: m["title"] for m in c.req("catalog.get", language=wrong)["mods"]}["note"] == "Note", "不是语言的编号，不改变"
        assert {m["id"]: m["title"] for m in c.req("catalog.get", language="zh")["mods"]}["note"] == "笔记"
    with OwnServer() as s:
        for system, settings, want in (("en_US.UTF-8", "{}", "Note"), ("zh_CN:en", "{}", "笔记"), ("C", "{}", "Note"),
                                       ("en", '{ "language": "zh" }', "笔记"), ("zh", '{ "language": "en" } // 说明', "Note")):
            s.write("settings.json", settings)
            s.restart(LANGUAGE=system)
            assert mod(s.client(), "note")["title"] == want, (system, settings)


def test_own_texts(_):
    """mod、功能和 layout 自己的译文"""
    with OwnServer() as s:
        c = s.client()
        s.mod("mine", title="我的", description="能干什么", options={"size": {"type": "int", "default": 1, "description": "大小"}},
              provides=["mine.go"])
        go = {"id": "mine.go", "version": 1, "title": "去", "description": "去那里", "input": {"title": {"type": "string", "description": "标题"}}}
        s.write("mods/mine/functions/mine.go.json", go)
        s.write("layouts/one.json", {"title": "第一个"})
        s.write("layouts/two/layout.json", {"title": "第二个"})
        soon("读到了", lambda: mod(c, "mine") and len(c.req("catalog.get")["layouts"]) == 3)
        c.req("catalog.get", language="en")
        assert mod(c, "mine")["title"] == "我的", "没有译文时是原文"
        first = mod(c, "mine")["revision"]
        s.write("mods/mine/i18n/en.json", {"我的": "Mine", "能干什么": "What it does", "大小": "Size", "去": "Go", "标题": "Title"})
        s.write("layouts/i18n/en.json", {"第一个": "First"})
        s.write("layouts/two/i18n/en.json", {"第二个": "Second"})
        soon("换成译文", lambda: mod(c, "mine")["title"] == "Mine" and {l["title"] for l in c.req("catalog.get")["layouts"]} == {"Default", "First", "Second"})
        m, f = mod(c, "mine"), next(f for f in c.req("catalog.get")["functions"] if f["id"] == "mine.go")
        assert m["description"] == "What it does" and m["revision"] != first, "界面要重新加载"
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
        soon("说明语法错误", lambda: any("mods/mine/i18n/en.json" in p and "语法" in p for p in problems(s, c)))
        assert mod(c, "mine")["title"] == "我的"


def test_setting(_):
    with OwnServer() as s:
        c = s.client()
        assert c.req("settings.set", name="language", value="en") == {}
        r = c.req("catalog.get")
        assert r["settings"]["language"] == "en" and mod(c, "note")["title"] == "笔记", "重新打开窗口后生效"
        for wrong in ("English", "e", 3, ["en"]):
            assert c.req("settings.set", name="language", value=wrong)["code"] == "bad_request", wrong
        assert c.req("settings.set", name="language", value=None) == {} and "language" not in c.req("catalog.get")["settings"]
        s.write("settings.json", '{ "language": "English" }')
        soon("说明写错了", lambda: any("English" in p and "例如 en" in p for p in problems(s, c)))
        assert "language" not in c.req("catalog.get")["settings"]


if __name__ == "__main__":
    main(globals())
