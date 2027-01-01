"""layout：列出和切换，已经打开的工作区跟着换，缺少的 mod 和它们的安装。用法见 protocol_lab.py。"""
import json, os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, Repo, main, panels, shape, soon

TERM = {"panel": "terminal"}
# 审阅、笔记等放在右边的显示在下面
BELOW = {"title": "下方", "workspace": {"column": [{"function": "terminal.open", "open": True}, {"other": True, "size": 300}]}}


def layouts(c):
    return {l["id"]: l for l in c.req("catalog.get")["layouts"]}


def missing(c, layout):
    return {m["mod"]: (m["from"], [(p["part"], p["instead"]) for p in m["places"]]) for m in layouts(c)[layout]["missing"]}


def start(c, *mods, **more):
    w = c.req("workspace.create", folder="/tmp", cols=60, rows=10, **more)["workspace"]
    for m in mods:
        c.req("panel.open", workspace=w, mod=m)
    return w


def use(c, name):
    soon("读到 " + name, lambda: name in layouts(c))
    assert c.req("layout.use", name=name) == {}, name
    soon("换用 " + name, lambda: c.req("catalog.get")["layout"]["id"] == name)


def settings(s):
    with open(s.config + "/settings.json") as f:
        return f.read()


def problems(s, c):
    return [p.replace(s.config + "/", "") for p in c.req("catalog.get")["problems"]]


def test_list(_):
    """列出全部，包括文件夹；写错的只在列表中说明"""
    with OwnServer() as s:
        c = s.client()
        assert layouts(c) == {"main": {"id": "main", "title": "默认", "problem": "", "missing": []}}
        s.write("layouts/below.json", BELOW)
        s.write("layouts/夜/layout.json", {"toolbar": [{"function": "terminal.open", "icon": "a.svg"}], "sounds": {"done": "ding.wav"},
                                          "tolbar": []})
        s.write("layouts/夜/ding.wav", "")
        s.write("layouts/bad.json", "{ 1 }")
        s.write("layouts/empty/readme.txt", "")
        soon("都读到了", lambda: len(layouts(c)) == 4)
        all_ = layouts(c)
        assert [all_[i]["title"] for i in ("below", "夜", "bad")] == ["下方", "夜", "bad"]
        assert "语法错误" in all_["bad"]["problem"] and not all_["below"]["problem"]
        assert problems(s, c) == [], "没有使用的，不打扰用户"

        use(c, "夜")
        r = c.req("catalog.get")
        assert r["toolbar"][0]["icon"] == s.config + "/layouts/夜/a.svg", r["toolbar"]
        assert problems(s, c) == ["layouts/夜/layout.json：不认识 tolbar，是不是 toolbar"], problems(s, c)
        # 文件夹中的改动也能发现
        s.write("layouts/夜/layout.json", {"title": "夜景", "sounds": {"done": "none.wav"}})
        soon("读到新的内容", lambda: layouts(c)["夜"]["title"] == "夜景")
        assert problems(s, c) == ["layouts/夜/layout.json：sounds 中的 done：没有文件 layouts/夜/none.wav"], problems(s, c)

        # 与自带的或者别的同名
        s.write("layouts/main.json", {"title": "假的"})
        s.write("layouts/below/layout.json", {"title": "另一个"})
        soon("说明重名", lambda: len(problems(s, c)) == 3)
        assert layouts(c)["main"]["title"] == "默认" and layouts(c)["below"]["title"] == "另一个", layouts(c)

        # 正在使用的写错时继续用原来的
        s.write("layouts/夜/layout.json", "{ 1 }")
        soon("说明错误", lambda: layouts(c)["夜"]["problem"])
        assert c.req("catalog.get")["layout"]["id"] == "夜"
        s.restart()  # 没有原来的可以用
        c = s.client()
        assert c.req("catalog.get")["layout"]["id"] == "main" and any("夜" in p for p in problems(s, c)), problems(s, c)


def test_use(_):
    """切换写进设置，注释不变；不能使用的不切换"""
    with OwnServer() as s:
        s.write("settings.json", '{\n  // 我的说明\n  "newMenu": [{"title": "终端"}]\n}\n')
        s.write("layouts/below.json", BELOW)
        s.write("layouts/bad.json", {"window": {"row": []}})
        c = s.client()
        soon("读到了", lambda: len(layouts(c)) == 3 and "newMenu" in settings(s))
        assert c.req("layout.use", name="none")["code"] == "bad_request"
        r = c.req("layout.use", name="bad")
        assert r["code"] == "bad_request" and layouts(c)["bad"]["problem"] in r["message"], r
        before = settings(s)
        assert c.req("layout.use", name="main") == {} and settings(s) == before, "已经在用，不必写"
        use(c, "below")
        assert settings(s) == '{\n  "layout": "below",\n  // 我的说明\n  "newMenu": [{"title": "终端"}]\n}\n', settings(s)
        use(c, "main")
        assert '"layout": "main"' in settings(s) and "我的说明" in settings(s)

        # 设置有错误时不改动它，说明原因
        s.write("settings.json", "{ 1 }")
        r = c.req("layout.use", name="below")
        assert "settings.json" in r["message"] and settings(s) == "{ 1 }", r

        # 安全模式：只有自带的，选择后正常打开时生效
        s.write("settings.json", {"layout": "below"})
        soon("换成 below", lambda: c.req("catalog.get")["layout"]["id"] == "below")
        c.req("catalog.get", safe=True)
        assert list(layouts(c)) == ["main"]
        assert c.req("layout.use", name="main") == {}
        assert json.loads(settings(s))["layout"] == "main"
        assert c.req("catalog.get", safe=False)["layout"]["id"] == "main"


def test_workspaces_follow(_):
    """已经打开的工作区跟着换：只移动面板，不关闭，也不新开"""
    with OwnServer() as s:
        for id_, more in {"a": {}, "b": {}, "main-mod": {"area": "main"}}.items():
            s.mod(id_, **more)
        s.write("layouts/below.json", BELOW)
        s.write("layouts/two.json", {"workspace": {"row": [{"mod": "a", "size": 0.25}, {"function": "terminal.open", "open": 2}, {"other": True}]}})
        c = s.client()
        soon("已经安装", lambda: len(layouts(c)) == 3 and len([m for m in c.req("catalog.get")["mods"] if not m["bundled"]]) == 3)
        plain, w, own = start(c), start(c, "a"), start(c, "a", mod="main-mod")
        right = {"row": [TERM, {"panel": "a", "width": 0.4}]}
        assert shape(c, w) == right
        ids = [[p["panel"] for p in panels(c, x)] for x in (plain, w, own)]
        terms = [p["input"] for p in panels(c, w)]
        mine = shape(c, own)

        use(c, "below")
        below = {"column": [TERM, {"panel": "a", "height": 300}]}
        assert shape(c, w) == below, shape(c, w)
        assert shape(c, plain) == TERM and shape(c, start(c, "a")) == below
        assert list(shape(c, own)) == ["column"] and shape(c, own)["column"][0]["panel"] == "main-mod", shape(c, own)
        use(c, "two")
        assert shape(c, w) == {"row": [{"panel": "a", "width": 0.25}, TERM]}, "不为它再开一个终端"
        assert [[p["panel"] for p in panels(c, x)] for x in (plain, w, own)] == ids and [p["input"] for p in panels(c, w)] == terms
        use(c, "main")
        assert shape(c, w) == right and shape(c, own) == mine

        # 每个 layout 的调整分别记住
        def move(edge):
            of = {p["mod"]: p["panel"] for p in panels(c, w)}
            c.req("panel.move", panel=of["a"], to=of["terminal"], edge=edge)
            return shape(c, w)
        other = start(c, "a")
        top = move("top")
        assert shape(c, other) == right, "只是调整时，别的工作区不动"
        use(c, "below")
        assert shape(c, w) == below
        left = move("left")
        assert left != below
        use(c, "main")
        assert shape(c, w) == shape(c, other) == top != right, shape(c, other)
        assert c.req("catalog.get")["layout"]["adjusted"] is True
        use(c, "below")
        assert shape(c, w) == shape(c, other) == left

        # 只影响自己的调整，换走以后不保留
        of = {p["mod"]: p["panel"] for p in panels(c, own)}
        c.req("panel.move", panel=of["main-mod"], to="", edge="right")
        use(c, "main")
        c.req("layout.restore", workspace=w)
        assert shape(c, own)["row"][0]["panel"] == "main-mod" if "row" in shape(c, own) else True
        assert not next(x for x in c.req("workspace.list")["workspaces"] if x["workspace"] == own)["adjusted"]

        # 改动正在使用的文件，已经打开的也跟着变
        use(c, "two")
        s.write("layouts/two.json", {"workspace": {"column": [{"mod": "a", "size": 200}, {"other": True}]}})
        soon("照新的摆放", lambda: shape(c, w) == {"column": [{"panel": "a", "height": 200}, TERM]})

        # 安全模式不移动它们；停止期间换了 layout，恢复时照新的摆放
        c.req("catalog.get", safe=True)
        assert shape(c, w) == {"column": [{"panel": "a", "height": 200}, TERM]}
        c.req("catalog.get", safe=False)
        # 保存的是几秒以前的，要等到它与现在相同：前面也换用过 two
        def saved():
            if not os.path.exists(s.base + "/state/workspaces.json"):
                return None
            with open(s.base + "/state/workspaces.json") as f:
                return next((x for x in json.load(f)["workspaces"] if x["workspace"] == w), None)
        soon("保存现在的样子", lambda: (saved() or {}).get("layout") == "two" and "200" in json.dumps(saved()["arrangement"]), 20)
        s.stop()
        s.write("settings.json", {"layout": "below"})
        s.start()
        c = s.client()
        soon("恢复", lambda: panels(c, w))
        assert shape(c, w) == left, ("包括在这个 layout 中的调整", shape(c, w), left, panels(c, w))


def test_missing(_):
    """缺少的 mod：说明用在哪里、从哪里取得，只问一次"""
    with OwnServer() as s:
        s.mod("here")
        s.mod("broken", main="none.qml")
        asks = lambda: c.req("catalog.get")["layout"]["asks"]
        full = {
            "window": {"row": [{"mod": "list"}, {"function": "workspace.list", "mod": "tree"}, {"content": True}]},
            "workspace": {"row": [{"function": "terminal.open", "open": True}, {"mod": "notes"}, {"mod": "here"}, {"mod": "broken"}]},
            "panel": [{"mod": "glow"}], "toolbar": [{"mod": "notes"}, {"function": "diff.view", "mod": "differ"}],
            "mods": {"notes": "https://example.com/notes", "extra": "/x/y#mods/extra", "here": "/z", "list": "ext::sh -c id",
                     "../up": "/z", "glow": "http://example.com/glow", "old": 1}}
        s.write("layouts/full.json", full)
        c = s.client()
        soon("读到了", lambda: "full" in layouts(c) and any(m["id"] == "here" for m in c.req("catalog.get")["mods"]))
        assert missing(c, "full") == {"list": ("", [("window", "")]), "tree": ("", [("window", "工作区列表")]),
                                      "notes": ("https://example.com/notes", [("workspace", ""), ("toolbar", "")]),
                                      "differ": ("", [("toolbar", "审阅")]), "glow": ("", [("panel", "面板的标题栏")]), "extra": ("/x/y#mods/extra", [])}, missing(c, "full")
        assert not asks(), "没有使用"
        use(c, "full")
        assert asks()
        told = " ".join(problems(s, c))
        assert all(x in told for x in ("mods：list", "mods：../up", "mods：glow", "mods：old")) and "notes" not in told, told
        window = c.req("catalog.get")["layout"]["window"]
        assert [p["mod"] for p in window["panels"]] == ["list", "toolbar", "workspaces"], window  # 留下位置，由窗口说明
        c.req("layout.asked")
        assert not asks()
        use(c, "main")
        s.restart()
        c = s.client()
        use(c, "full")
        assert not asks(), "只问一次，重启后也是"
        assert missing(c, "full")
        s.write("layouts/full.json", {**full, "panel": [{"mod": "glow"}, {"mod": "more"}]})
        soon("又多了一个", asks)
        for id_ in ("list", "tree", "differ", "notes", "glow", "extra", "more"):
            s.mod(id_)
        soon("都装上了", lambda: missing(c, "full") == {})
        assert not asks()
        # 用户自己卸载的，不再问
        s.write("layouts/full.json", {**full, "panel": [{"mod": "last"}]})
        s.mod("last")
        soon("装上了", lambda: "last" not in missing(c, "full") and any(m["id"] == "last" for m in c.req("catalog.get")["mods"]))
        shutil.rmtree(s.config + "/mods/last")
        soon("卸载了", lambda: "last" in missing(c, "full"))
        assert not asks()
        # 另存的 layout 也知道从哪里取得
        assert c.req("layout.save", name="copy") == {"layout": "copy"}
        with open(s.config + "/layouts/copy.json") as f:
            assert json.load(f)["mods"]["notes"] == "https://example.com/notes"


def test_mods_of_other_layouts(_):
    """为一个 layout 安装的列表、工具栏和标题栏，不用在没有写明它的 layout 里"""
    with OwnServer() as s:
        s.write("layouts/cards.json", {"window": {"row": [{"function": "workspace.list", "mod": "cards"}, {"function": "mod.bar"}, {"content": True}]},
                                       "panel": [{"function": "panel.bar", "mod": "strip"}], "toolbar": [{"function": "diff.view", "mod": "differ"}]})
        s.write("layouts/plain.json", {"window": {"row": [{"function": "workspace.list"}, {"content": True}]}, "mods": {"cards": "/x/y"}})
        s.write("layouts/other.json", {"window": {"row": [{"function": "workspace.list"}, {"content": True}]}})
        s.mod("cards", provides=["workspace.list"], scope="window")
        s.mod("strip", provides=["panel.bar"], scope="panel")
        s.mod("differ", provides=["diff.view"])
        c = s.client()
        soon("读到了", lambda: len({"cards", "strip", "differ"} & {m["id"] for m in c.req("catalog.get")["mods"]}) == 3)

        def used(function="workspace.list"):
            now = c.req("catalog.get")
            frame = {p["function"]: p["mod"] for p in now["layout"]["window"]["panels"]}
            return frame["workspace.list"], now["layout"]["bar"]
        assert used() == ("workspaces", "panel-bar"), used()
        first = next(f for f in c.req("catalog.get")["functions"] if f["id"] == "diff.view")["providers"][0]
        assert first == "differ", "工作区中的面板用户可以自己换，仍然先用后来装的"
        use(c, "cards")
        assert used() == ("cards", "strip"), used()
        use(c, "other")
        assert used() == ("workspaces", "panel-bar"), used()
        use(c, "plain")
        assert used()[0] == "cards", "layout 说明需要它，只是没有写在哪个位置上"
        # 没有 layout 写明的，仍然到处都用；只有它能用时也用它
        use(c, "main")
        s.mod("mine", provides=["workspace.list"], scope="window")
        soon("用上了", lambda: used()[0] == "mine")
        shutil.rmtree(s.config + "/mods/mine")
        c.req("mod.failed", mod="workspaces", revision=next(m for m in c.req("catalog.get")["mods"] if m["id"] == "workspaces")["revision"], message="打不开")
        soon("只有它能用", lambda: used()[0] == "cards")


def test_images(_):
    """背景图片：路径，写在哪里，找不到时，用户调整和另存以后仍在，间距中的拖动"""
    with OwnServer() as s:
        c = s.client()
        slot = {"function": "terminal.open", "open": True, "image": "term.png"}
        layout = {"theme": {"gap": 10}, "window": {"content": True, "image": "../all.png"},
                  "workspace": {"row": [slot, {"other": True, "size": 0.5, "image": "/no/such.png"}], "image": "work.png", "fit": "tile"}}
        for name in ("p/term.png", "p/work.png", "all.png"):
            s.write("layouts/" + name, "1")
        s.write("layouts/p/layout.json", layout)
        use(c, "p")
        at = s.config + "/layouts/"
        info = c.req("catalog.get")["layout"]
        assert info["images"] == {"window": {"path": at + "all.png", "fit": "cover"}, "workspace": {"path": at + "p/work.png", "fit": "tile"}}, info
        assert problems(s, c) == ["layouts/p/layout.json：找不到图片 /no/such.png"], problems(s, c)
        assert info["window"]["tree"]["column"][1] == {"content": True}, info["window"]  # 补上的工具栏不影响整个窗口的图片

        w = start(c, "review")
        ids = [p["panel"] for p in panels(c, w)]
        tree = lambda: next(x for x in c.req("workspace.list")["workspaces"] if x["workspace"] == w)["tree"]
        pictures = lambda: [(n["panel"], n.get("image", {}).get("path")) for n in tree()["row"]]
        assert pictures() == [(ids[0], at + "p/term.png"), (ids[1], "/no/such.png")], tree()

        # 分界线：两份加上中间的 10 个像素是全部
        c.req("workspace.resize", workspace=w, path=[], sizes=[495, 495])
        assert tree()["row"][1]["width"] == 0.495, tree()
        c.req("panel.move", panel=ids[1], to=ids[0], edge="left")
        assert pictures() == [(ids[1], "/no/such.png"), (ids[0], at + "p/term.png")], tree()
        assert c.req("layout.save", name="copy")["layout"] == "copy"
        soon("换用另存的", lambda: c.req("catalog.get")["layout"]["id"] == "copy")
        assert c.req("catalog.get")["layout"]["images"] == info["images"]
        w = start(c, "review")
        assert [path for _, path in pictures()] == ["/no/such.png", at + "p/term.png"], tree()

        # 图片换了内容，窗口据此重新读取
        use(c, "p")
        before = c.req("catalog.get")["layout"]["revision"]
        s.write("layouts/p/term.png", "22")
        soon("发现图片变了", lambda: c.req("catalog.get")["layout"]["revision"] != before)

        # 写错的
        for wrong, why in (({"row": [{"column": [slot, {"other": True}], "image": "a.png"}]}, "image 只能写在最外层，或者某一个位置上"),
                           ({"row": [{**slot, "fit": "fill"}, {"other": True}]}, "fit 不能是 fill")):
            s.write("layouts/wrong.json", {"workspace": wrong})
            soon("说明 " + why, lambda: "wrong" in layouts(c) and why in layouts(c)["wrong"]["problem"])


def test_effects(_):
    """效果是 layout 的一部分：不需要安装，换走以后没有，也不能当作 mod 打开"""
    qml = "import Cerdr\nPanel {}\n"
    with OwnServer() as s:
        s.write("layouts/夜/layout.json", {"panel": [{"effect": "b.qml"}, {"function": "panel.bar"}, {"effect": "more/a.qml"}, {"effect": "./b.qml"},
                                                     {"effect": "none.qml"}, {"effect": "../loose.qml"}, {"effect": "/etc/hosts"}, {"mod": "plain"}]})
        s.write("layouts/夜/b.qml", qml)
        s.write("layouts/夜/more/a.qml", qml)
        s.write("layouts/loose.qml", qml)
        s.mod("plain")
        c = s.client()
        catalog = lambda: c.req("catalog.get")
        of = lambda: {m["id"]: m for m in catalog()["mods"] if m["scope"] == "effect"}
        soon("读到了", lambda: "夜" in layouts(c) and any(m["id"] == "plain" for m in catalog()["mods"]))
        assert of() == {} and missing(c, "夜") == {}
        use(c, "夜")
        assert not catalog()["layout"]["asks"]
        assert catalog()["layout"]["effects"] == ["夜/b.qml", "夜/more/a.qml"] == list(of()), catalog()["layout"]
        a = of()["夜/more/a.qml"]
        assert (a["dir"], a["main"], a["openable"], a["bundled"]) == (s.config + "/layouts/夜", "more/a.qml", False, False), a
        told = problems(s, c)
        for part in ("找不到效果 none.qml", "效果 ../loose.qml 应放在", "效果 /etc/hosts 应放在", "plain 不是标题栏"):
            assert len([p for p in told if part in p]) == 1, (part, told)
        assert "code" in c.req("panel.open", workspace=start(c), mod="夜/b.qml"), "不能打开"
        # 修改以后有新的版本；打不开的不再显示，改好以后再试
        assert c.req("mod.failed", mod="夜/b.qml", revision=of()["夜/b.qml"]["revision"], message="坏了") == {"mod": ""}
        assert catalog()["layout"]["effects"] == ["夜/more/a.qml"]
        s.write("layouts/夜/b.qml", qml + "// 改好了\n")
        soon("再试", lambda: catalog()["layout"]["effects"] == ["夜/b.qml", "夜/more/a.qml"])
        # 另存的 layout 仍然使用原来的文件
        c.req("layout.save", name="copy")
        soon("换用 copy", lambda: catalog()["layout"]["id"] == "copy")
        assert catalog()["layout"]["effects"] == ["夜/b.qml", "夜/more/a.qml"], problems(s, c)
        use(c, "main")
        assert of() == {} and catalog()["layout"]["effects"] == []
        s.write("layouts/bad.json", {"panel": [{"effect": "a.qml", "mod": "plain"}]})
        soon("不能写在一起", lambda: "effect" in layouts(c).get("bad", {"problem": ""})["problem"])


def test_fold(_):
    """收起列表所在的一列：宽度固定，展开后与原来相同，换 layout 和重新启动以后都还在"""
    with OwnServer() as s:
        c = s.client()

        def now():
            return c.req("catalog.get")["layout"]

        def column():
            return next(p for p in now()["window"]["tree"]["row"] if "column" in p and "content" not in str(p))

        first = now()["window"]
        assert first["side"] == "left" and now()["folded"] is False and column()["width"] == 250, first
        c.req("layout.resize", path=[], sizes=[300, 900])
        assert c.req("layout.fold", folded=True) == {}
        soon("通知窗口", lambda: any(e["t"] == "catalog.changed" and e["layout"]["folded"] for e in c.events))
        assert now()["folded"] is True and now()["window"]["side"] == "left"
        assert column() == {"column": [{"panel": "0"}, {"panel": "1"}], "width": 48, "fixed": True, "line": False}, column()
        assert now()["window"]["panels"] == first["panels"]
        # 收起时调整别的分界线，不会把很窄的宽度记下来；其中上下两个列表的大小照常能调
        c.req("layout.resize", path=[], sizes=[48, 1152])
        c.req("layout.resize", path=[0], sizes=[100, 300])
        assert round(column()["column"][1]["height"], 2) == 0.75 and column()["width"] == 48, column()
        # 另存的是展开的
        assert c.req("layout.save", name="mine") == {"layout": "mine"}
        soon("改用它", lambda: now()["id"] == "mine")
        with open(s.config + "/layouts/mine.json") as f:
            saved = json.load(f)
        assert "fixed" not in str(saved) and '"width": 300' in json.dumps(saved), saved["window"]
        assert column()["width"] == 48

        s.restart()
        c = s.client()
        assert column()["width"] == 48, "重新启动后还在"
        c.req("layout.fold", folded=False)
        assert column()["width"] == 300 and "fixed" not in column() and now()["folded"] is False, column()

        # 列表在右边、没有写大小、不在旁边单独的一列，以及由指定的 mod 显示
        lists, content = {"function": "workspace.list"}, {"content": True}
        s.write("layouts/right.json", {"window": {"row": [content, {"mod": "workspaces", "size": 0.2}]}})
        s.write("layouts/rest.json", {"window": {"row": [lists, {**content, "size": 900}]}})
        s.write("layouts/top.json", {"window": {"column": [{**lists, "size": 60}, content]}})
        s.write("layouts/none.json", {"window": content})
        c.req("layout.fold", folded=True)
        bar, narrow = {"panel": "toolbar", "height": 34}, {"panel": "workspaces", "width": 48, "fixed": True}  # 没有写工具栏的，自动补在上方

        def tree_():  # 面板的次序换成 mod 的名称
            window, text = now()["window"], json.dumps(now()["window"]["tree"])
            for i, p in enumerate(window["panels"]):
                text = text.replace(f'"panel": "{i}"', f'"panel": "{p["mod"]}"')
            return json.loads(text)
        for name, side, tree in (
                ("right", "right", [bar, {"row": [content, narrow]}]),
                ("rest", "left", [bar, {"row": [narrow, content]}]),
                ("top", "", [bar, {"panel": "workspaces", "height": 60}, content]),
                ("none", "", [bar, content])):
            use(c, name)
            assert (now()["window"]["side"], tree_()) == (side, {"column": tree}), (name, now()["window"])
        use(c, "right")
        c.req("layout.fold", folded=False)
        assert tree_() == {"column": [bar, {"row": [content, {"panel": "workspaces", "width": 0.2}]}]}


def test_install(_):
    """从 git 仓库安装，成功的立即可以使用"""
    with OwnServer() as s:
        def repo(name, **files):
            r = Repo(f"{s.base}/{name}")
            for path, content in files.items():
                r.write(path.replace("__", "/"), content if isinstance(content, str) else json.dumps(content))
            r.commit()
            return r.folder
        info = lambda id_: {"id": id_, "title": id_, "main": "Main.qml"}
        qml = "import Cerdr\nPanel {}\n"
        one = repo("one", **{"mod.json": "// 说明\n" + json.dumps(info("one")), "Main.qml": qml})
        many = repo("many", **{"mods__two__mod.json": info("two"), "mods__two__Main.qml": qml, "mods__wrong__mod.json": info("other")})
        s.write("layouts/full.json", {"workspace": {"row": [{"function": "terminal.open", "open": True}, {"mod": "one", "size": 0.25}]},
                                      "mods": {"one": "file://" + one, "two": many + "#mods/two", "wrong": many + "#mods/wrong",
                                               "none": many + "#mods/none", "up": many + "#../one", "gone": s.base + "/gone"},
                                      "toolbar": [{"mod": "nowhere"}]})
        c = s.client()
        use(c, "full")
        w = start(c)
        every = ["one", "two", "wrong", "none", "up", "gone", "nowhere", "别的"]
        assert c.req("layout.install", name="full", mods=[]) == {"installed": [], "failed": []}
        assert c.req("layout.install", name="full", mods="one")["code"] == "failed"
        assert c.req("layout.install", name="full", mods=["two"]) == {"installed": ["two"], "failed": []}, "只装选中的"
        assert os.listdir(s.config + "/mods") == ["two"]
        shutil.rmtree(s.config + "/mods/two")
        soon("又缺少了", lambda: "two" in missing(c, "full"))
        r = c.req("layout.install", name="full", mods=every)
        assert sorted(r["installed"]) == ["one", "two"], r
        failed = {f["mod"]: f["message"] for f in r["failed"]}
        assert set(failed) == {"wrong", "none", "up", "gone"}, failed
        assert "不是 wrong" in failed["wrong"] and "没有 mod.json" in failed["none"] and "不在仓库里" in failed["up"], failed
        assert "不能取得" in failed["gone"] and s.base + "/gone" in failed["gone"], failed
        soon("可以使用", lambda: set(missing(c, "full")) == {"wrong", "none", "up", "gone", "nowhere"})
        assert sorted(os.listdir(s.config + "/mods")) == ["one", "two"], "不留下没有做完的"
        assert all(os.listdir(f"{s.config}/mods/{m}").count(".source.json") == 1 and not os.path.exists(f"{s.config}/mods/{m}/.git") for m in ("one", "two"))
        c.req("panel.open", workspace=w, mod="one")
        assert shape(c, w) == {"row": [TERM, {"panel": "one", "width": 0.25}]}, shape(c, w)
        assert c.req("layout.install", name="main", mods=every) == {"installed": [], "failed": []}
        assert c.req("layout.install", name="不存在", mods=every) == {"installed": [], "failed": []}


if __name__ == "__main__":
    main(globals())
