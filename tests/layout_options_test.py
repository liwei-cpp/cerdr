"""layout 的参数：按参数选内容，用户的选择，全部组合都检查。用法见 protocol_lab.py。"""
import json, os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, main, panels, shape, soon

FAMILY = """{
  // 两个用来选择的，两个只填进去
  "title": "一套",
  "options": {
    "time": { "type": "string", "values": ["黑夜", "白天"], "default": "黑夜", "description": "背景" },
    "agents": { "type": "bool", "default": true, "description": "单独的列表" },
    "size": { "type": "int", "default": 14, "min": 10, "max": 18, "description": "字号" },
    "code": { "type": "font", "fixed": true, "default": "monospace", "description": "终端的字体" },
    "main": { "type": "color", "default": "#c9a961", "description": "强调色" }
  },
  "theme": {
    "base": { "$time": { "黑夜": "night", "白天": "light" } },
    "fontSize": "$size", "terminalFont": "$code", "accent": "$main"
  },
  "window": { "row": [
    { "column": [
      { "function": "workspace.list", "input": { "agents": { "$agents": { "true": false, "false": true } } } },
      { "$agents": { "true": { "function": "agent.list" } } }
    ], "size": 250 },
    { "column": [{ "function": "mod.bar", "size": 34 }, { "content": true }] }
  ] },
  "workspace": {
    "row": [{ "function": "terminal.open", "open": true }, { "other": true, "size": 0.4, "image": { "$time": { "黑夜": "side-night.png", "白天": "side-day.png" } } }],
    "image": { "$time": { "黑夜": "night.png", "白天": "day.png" } }
  },
  "panel": [{ "function": "panel.bar" }, { "effect": "Glow.qml", "options": { "size": "$size", "color": "$main", "on": "$agents" } }],
  "styles": { "workspaces": { "options": { "mark": { "$time": { "白天": "bar" } } } } }
}"""


def family(s, id_="family", content=FAMILY):
    s.write(f"layouts/{id_}/layout.json", content)
    s.write(f"layouts/{id_}/Glow.qml", "import Cerdr\nPanel {}\n")
    for name in ("night", "day", "side-night", "side-day"):
        s.write(f"layouts/{id_}/{name}.png", "")


def layout(c):
    return c.req("catalog.get")["layout"]


def options(c):
    return {o["id"]: o["value"] for o in layout(c)["options"]}


def lists(c):
    return [(p["function"], p["input"]) for p in layout(c)["window"]["panels"]]


def picture(entry):
    return os.path.basename(entry["image"]["path"])


def problems(s, c):
    return [p.replace(s.config + "/", "") for p in c.req("catalog.get")["problems"]]


def chosen(s, id_="family"):
    try:
        with open(f"{s.config}/styles/{id_}/options.json") as f:
            return json.loads(f.read())
    except FileNotFoundError:
        return None


def test_choose(_):
    """参数决定主题、图片、列表、效果和样式；选择写进文件，与默认相同的不写"""
    with OwnServer() as s:
        family(s)
        s.write("settings.json", {"layout": "family"})
        c = s.client()
        soon("读到了", lambda: layout(c)["id"] == "family")
        assert problems(s, c) == [], problems(s, c)
        all_ = layout(c)["options"]
        assert [o["id"] for o in all_] == ["time", "agents", "size", "code", "main"], "按文件中的次序"
        assert all_[0]["texts"] == ["黑夜", "白天"] and all_[0]["description"] == "背景" and all_[3]["fixed"], all_
        r = c.req("catalog.get")
        dark = r["theme"]["background"]
        assert r["theme"]["fontSize"] == 14 and r["theme"]["accent"] == "#c9a961" and r["theme"]["dark"], r["theme"]
        assert lists(c)[:2] == [("workspace.list", {"agents": False}), ("agent.list", {})], lists(c)
        assert picture({"image": layout(c)["images"]["workspace"]}) == "night.png"
        mark = lambda: next(m for m in c.req("catalog.get")["mods"] if m["id"] == "workspaces")["options"]["mark"]["value"]
        glow = lambda: {k: o["value"] for k, o in next(m for m in c.req("catalog.get")["mods"] if m["scope"] == "effect")["options"].items()}
        usual = mark()
        assert usual != "bar" and glow() == {"size": 14, "color": "#c9a961", "on": True}, (usual, glow())
        assert not next(m for m in c.req("catalog.get")["mods"] if m["scope"] == "effect")["adjustable"], "不在样式列表中"
        revision = next(m for m in c.req("catalog.get")["mods"] if m["scope"] == "effect")["revision"]
        assert chosen(s) is None

        # 不写值时换成下一个；应答时已经生效
        assert c.req("layout.set", name="time") == {"value": "白天"} and chosen(s) == {"time": "白天"}
        r = c.req("catalog.get")
        assert r["theme"]["background"] != dark and not r["theme"]["dark"] and mark() == "bar"
        assert picture({"image": layout(c)["images"]["workspace"]}) == "day.png"
        assert c.req("layout.set", name="agents", value="false") == {"value": False}  # 文字也可以，例如来自快捷键
        assert lists(c)[:2] == [("workspace.list", {"agents": True}), ("mod.bar", {})], lists(c)
        assert c.req("layout.set", name="size", value=17) == {"value": 17}
        assert c.req("layout.set", name="main", value="#112233") == {"value": "#112233"}
        assert c.req("layout.set", name="code", value="Some Font") == {"value": "Some Font"}
        r = c.req("catalog.get")
        assert (r["theme"]["fontSize"], r["theme"]["accent"], r["theme"]["terminalFont"]) == (17, "#112233", "Some Font"), r["theme"]
        assert glow() == {"size": 17, "color": "#112233", "on": False}
        assert revision == next(m for m in r["mods"] if m["scope"] == "effect")["revision"], "效果不必重新加载"

        # 不能用的
        for name, value, why in (("size", 40, "不能大于"), ("size", "大", "整数"), ("time", "黄昏", "黑夜、白天"), ("main", "red", "颜色"),
                                 ("size", None, "要写明"), ("none", 1, "没有参数 none")):
            r = c.req("layout.set", name=name, value=value)
            assert r["code"] == "bad_request" and why in r["message"], (name, value, r)
        assert options(c) == {"time": "白天", "agents": False, "size": 17, "code": "Some Font", "main": "#112233"}

        # 每个 layout 各记各的，重新启动以后还在
        s.write("layouts/other.json", FAMILY.replace("一套", "另一套").replace("Glow.qml", "family/Glow.qml"))
        soon("读到另一套", lambda: any(l["id"] == "other" for l in c.req("catalog.get")["layouts"]))
        assert c.req("layout.use", name="other") == {}
        assert options(c)["time"] == "黑夜" and options(c)["size"] == 14
        assert c.req("layout.use", name="family") == {} and options(c)["time"] == "白天"
        s.restart()
        c = s.client()
        assert options(c)["time"] == "白天" and options(c)["agents"] is False

        # 安全模式下没有参数，也不能改
        assert c.req("catalog.get", safe=True)["layout"]["options"] == []
        assert c.req("layout.set", name="time")["code"] == c.req("layout.reset")["code"] == "bad_request"
        assert c.req("catalog.get", safe=False)["layout"]["id"] == "family"

        # 全部恢复默认；同时改几个时一个也不丢
        assert c.req("layout.reset") == {} and chosen(s) is None
        assert options(c) == {"time": "黑夜", "agents": True, "size": 14, "code": "monospace", "main": "#c9a961"}, options(c)
        assert c.req("layout.reset") == {}
        for _ in range(5):
            others = [s.client() for _ in range(3)]
            for one, (name, value) in zip(others, (("time", "白天"), ("agents", False), ("size", 12))):
                one.send(t="req", id=1, m="layout.set", p={"name": name, "value": value})
            soon("都写进去了", lambda: chosen(s) == {"time": "白天", "agents": False, "size": 12})
            c.req("layout.reset")
        s.write("styles/family/terminal/style.json", {})
        c.req("layout.set", name="size", value=12)
        c.req("layout.reset")
        assert chosen(s) is None and os.path.exists(s.config + "/styles/family/terminal/style.json"), "样式留着"
        shutil.rmtree(s.config + "/styles/family")

        # 恢复默认的不留在文件里，都是默认时文件也没有了；用户的注释不变
        s.write("styles/family/options.json", '{\n  // 我的\n  "time": "白天",\n  "size": 12\n}\n')
        soon("读到文件", lambda: options(c)["size"] == 12)
        c.req("layout.set", name="time")
        with open(s.config + "/styles/family/options.json") as f:
            assert f.read() == '{\n  // 我的\n  "size": 12\n}\n'
        c.req("layout.set", name="size", value=14)
        assert chosen(s) is None and not os.path.exists(s.config + "/styles/family")

        # 文件中写错的用默认的，并说明；作者已经去掉的不算错误
        s.write("styles/family/options.json", {"time": "黄昏", "gone": 1, "size": 11})
        soon("说明写错的", lambda: any("time" in p for p in problems(s, c)))
        assert problems(s, c) == ["styles/family/options.json：time 不能是 黄昏，可以用 黑夜、白天"], problems(s, c)
        assert options(c)["time"] == "黑夜" and options(c)["size"] == 11
        s.write("styles/family/options.json", "[1")
        soon("说明语法错误", lambda: any("语法" in p for p in problems(s, c)))
        assert options(c)["size"] == 14


def test_mistakes(_):
    """写错的说明原因，不能选用；现在没有选的写法也检查"""
    with OwnServer() as s:
        c = s.client()
        time = {"type": "string", "values": ["a", "b"], "default": "a", "description": "时间"}
        size = {"type": "int", "default": 2, "min": 1, "max": 3, "description": "大小"}
        cases = {
            "unknown": ({"theme": {"$none": {}}}, "options 中没有这个参数"),
            "word": ({"title": "$none"}, "$none"),
            "value": ({"theme": {"$time": {"c": "dark"}}}, "可以用 a、b"),
            "hidden": ({"theme": {"$time": {"b": {"$none": {}}}}}, "$none"),
            "mixed": ({"theme": {"$time": {}, "base": "dark"}}, "单独写成一个对象"),
            "number": ({"theme": {"$size": {}}}, "不能用来选择"),
            "shape": ({"theme": {"$time": 1}}, "应为一个对象"),
            "empty": ({"workspace": {"row": [{"$time": {"a": {"other": True}}}]}}, "time 为 b 时，workspace"),
            "content": ({"window": {"$time": {"b": {"row": [{"function": "agent.list"}]}, "a": {"content": True}}}}, "time 为 b 时，window"),
        }
        for id_, (content, _) in cases.items():
            s.write(f"layouts/{id_}.json", {"options": {"time": time, "size": size}, **content})
        definitions = {
            "type": ({"a": {**time, "type": "path"}}, "type 不能是 path"), "values": ({"a": {**time, "values": []}}, "values"),
            "range": ({"a": {"type": "int", "default": 1, "description": "x"}}, "min 和 max"), "order": ({"a": {**size, "min": 3}}, "min"),
            "default": ({"a": {**time, "default": "c"}}, "default"), "name": ({"a-b": time}, "不能用作名称"),
            "about": ({"a": {"type": "bool", "default": True}}, "description"), "list": ([1], "应为一个对象"),
            "many": ({f"o{i}": {"type": "bool", "default": True, "description": "x"} for i in range(9)}, "最多 256"),
        }
        for id_, (given, _) in definitions.items():
            toolbar = [{f"$o{i}": {"true": {"function": "diff.view"}}} for i in range(9)] if id_ == "many" else []
            s.write(f"layouts/{id_}.json", {"options": given, "toolbar": toolbar})
        all_ = {**cases, **definitions}
        found = lambda: {l["id"]: l["problem"] for l in c.req("catalog.get")["layouts"]}
        soon("都读到了", lambda: len(found()) == len(all_) + 1)
        for id_, (_, why) in all_.items():
            assert why in found()[id_], (id_, why, found()[id_])
            assert c.req("layout.use", name=id_)["code"] == "bad_request"

        # 没有参数时，以 $ 开头的只是普通的文字；有参数时，不像名称的也是
        s.write("layouts/shell.json", {"workspace": {"function": "terminal.open", "open": True, "input": {"command": "$SHELL"}}})
        s.write("layouts/price.json", {"options": {"size": {**size, "values": ["x"]}}, "title": "价格", "workspace": {"other": True, "input": {"text": "$5 和 $size"}}})
        soon("读到了", lambda: {"shell", "price"} <= set(found()))
        assert found()["shell"] == found()["price"] == "", found()

        # 现在没有选的内容里写错的字段和找不到的图片，选用以后就说明
        s.write("layouts/quiet.json", {"options": {"time": time}, "workspace": {"other": True, "image": {"$time": {"b": "none.png"}}},
                                       "theme": {"$time": {"b": {"acent": "#112233"}}}})
        soon("读到了", lambda: "quiet" in found())
        assert c.req("layout.use", name="quiet") == {}
        assert problems(s, c) == ["layouts/quiet.json：theme：不认识 acent，是不是 accent", "layouts/quiet.json：找不到图片 layouts/none.png"], problems(s, c)


def test_adjusted(_):
    """只换图片时，拖动过的大小还在，打开的工作区不重新摆放；摆法不同的分别记住"""
    with OwnServer() as s:
        family(s, content=FAMILY.replace('{ "other": true, "size": 0.4,', '{ "other": true, "size": { "$agents": { "true": 0.4, "false": 0.3 } },'))
        s.write("settings.json", {"layout": "family"})
        s.mod("a")
        c = s.client()
        soon("读到了", lambda: layout(c)["id"] == "family" and any(m["id"] == "a" for m in c.req("catalog.get")["mods"]))
        w = c.req("workspace.create", folder="/tmp", cols=60, rows=10)["workspace"]
        c.req("panel.open", workspace=w, mod="a")
        side = lambda: shape(c, w)["row"][1]
        assert picture(side()) == "side-night.png" and side()["width"] == 0.4, side()
        assert c.req("workspace.resize", workspace=w, path=[], sizes=[499, 500]) == {}
        assert side()["width"] == 0.5, side()
        c.req("layout.set", name="time")
        soon("换了图片", lambda: picture(side()) == "side-day.png")
        assert side()["width"] == 0.5 and layout(c)["adjusted"], side()
        # 以后新建的也是
        other = c.req("workspace.create", folder="/tmp", cols=60, rows=10)["workspace"]
        c.req("panel.open", workspace=other, mod="a")
        assert shape(c, other)["row"][1]["width"] == 0.5 and picture(shape(c, other)["row"][1]) == "side-day.png"

        # 另一种摆法没有调整过；调整它以后，换回来时原来的还在
        c.req("layout.set", name="agents")
        soon("换了摆法", lambda: side()["width"] == 0.3)
        assert not layout(c)["adjusted"]
        c.req("workspace.resize", workspace=w, path=[], sizes=[799, 200])
        assert side()["width"] == 0.2, side()
        c.req("layout.set", name="agents")
        soon("换回来", lambda: side()["width"] == 0.5)
        s.restart()
        c = s.client()
        c.req("layout.set", name="agents")
        assert layout(c)["adjusted"], "重新启动以后也记得"
        c.req("layout.restore", workspace="")
        assert not layout(c)["adjusted"]
        c.req("layout.set", name="agents")
        assert layout(c)["adjusted"], "只恢复现在的这一种"

        # 另存时按现在选的固定下来，效果照样有它的参数
        c.req("layout.set", name="size", value=16)
        assert c.req("layout.save", name="copy") == {"layout": "copy"}
        soon("改用新的", lambda: layout(c)["id"] == "copy")
        assert problems(s, c) == [], problems(s, c)
        r = c.req("catalog.get")
        assert r["layout"]["options"] == [] and r["theme"]["fontSize"] == 16 and not r["theme"]["dark"]
        assert picture({"image": r["layout"]["images"]["workspace"]}) == "day.png"
        assert next(m for m in r["mods"] if m["scope"] == "effect")["options"]["size"]["value"] == 16


def test_translated(_):
    """名称和几选一的文字按界面的语言，写进文件的仍是原文"""
    with OwnServer() as s:
        family(s)
        s.write("layouts/family/i18n/en.json", {"背景": "Background", "黑夜": "Night", "白天": "Day"})
        s.write("settings.json", {"layout": "family"})
        c = s.client()
        soon("读到了", lambda: layout(c)["id"] == "family")
        time = c.req("catalog.get", language="en")["layout"]["options"][0]
        assert (time["description"], time["texts"], time["value"]) == ("Background", ["Night", "Day"], "黑夜"), time
        assert c.req("layout.set", name="time") == {"value": "白天"} and chosen(s) == {"time": "白天"}


main(globals())
