"""mod 的样式：mod 说明哪些能调，layout、用户选用的样式和设置怎样填写，谁优先。用法见 protocol_lab.py。"""
import os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, main, soon

OPTIONS = {
    "size": {"type": "int", "default": 20, "min": 10, "max": 50, "description": "大小"},
    "tint": {"type": "color", "default": "#336699"},
    "shape": {"type": "string", "default": "round", "values": ["round", "square"]},
    "ratio": {"type": "number", "default": 0.5, "min": 0},
    "on": {"type": "bool", "default": True},
    "picture": {"type": "path", "default": ""},
}


def mod(c, id_):
    return next((m for m in c.req("catalog.get")["mods"] if m["id"] == id_), {})


def values(c, id_="m"):
    return {k: o["value"] for k, o in mod(c, id_).get("options", {}).items()}


def problems(s, c):
    return [p.replace(s.config + "/", "") for p in c.req("catalog.get")["problems"]]


class Styled(OwnServer):
    """装有 mod m，使用 layout look，里面有几张图片"""

    def __enter__(self):
        super().__enter__()
        for name in ("mods/m/own.svg", "layouts/look/a.svg", "layouts/look/pic.png", "mine.svg"):
            self.write(name, name)
        self.mod("m", icon="own.svg", options=OPTIONS)
        self.layout({})
        self.settings()
        c = self.client()
        soon("准备好", lambda: mod(c, "m") and c.req("catalog.get")["layout"]["id"] == "look")
        return self

    def layout(self, styles, **more):
        self.write("layouts/look/layout.json", {"styles": styles, **more})

    def settings(self, styles=None, **more):
        self.write("settings.json", {"layout": "look", **({} if styles is None else {"styles": styles}), **more})


def test_declare(_):
    """mod 说明的选项：默认值，写错的定义"""
    with Styled() as s:
        c = s.client()
        assert values(c) == {k: o["default"] for k, o in OPTIONS.items()}
        assert mod(c, "m")["options"]["size"] == {**OPTIONS["size"], "value": 20}, mod(c, "m")["options"]
        assert mod(c, "m")["icon"] == s.config + "/mods/m/own.svg" and mod(c, "terminal")["icon"].startswith("/")
        assert mod(c, "toolbar")["options"]["location"]["value"] is True and mod(c, "review")["options"] == {}
        assert problems(s, c) == [], problems(s, c)
        for wrong, why in (({"a": {"type": "int"}}, "a 缺少 default"), ({"a": {"type": "size", "default": 1}}, "a 的 type 不能是 size"),
                           ({"a": {"type": "int", "default": "1"}}, "default：a 应为整数"),
                           ({"a": {"type": "int", "default": 5, "max": 4}}, "default：a 不能大于 4"),
                           ({"a": {"type": "int", "default": 5, "min": "x"}}, "a 的 min 应为数字"),
                           ({"a": {"type": "string", "default": "x", "values": "x"}}, "a 的 values 应为文字的数组"),
                           ({"a": {"type": "color", "default": "red"}}, "default：a 应为颜色")):
            s.mod("m", options=wrong)
            soon(why, lambda: any(p.startswith("mods/m/mod.json：options 中的 " + why) for p in problems(s, c)))
            assert values(c)["size"] == 20, "继续用原来的"


def test_layers(_):
    """逐项决定：设置，用户为这个 layout 选用的，layout，mod。写错的改用下一级的"""
    with Styled() as s:
        c = s.client()
        s.layout({"m": {"icon": "a.svg", "options": {"size": 30, "tint": "#111111", "shape": "square", "picture": "pic.png"}}})
        soon("layout 的", lambda: values(c)["size"] == 30)
        look = s.config + "/layouts/look/"
        assert values(c) == {"size": 30, "tint": "#111111", "shape": "square", "ratio": 0.5, "on": True, "picture": look + "pic.png"}, values(c)
        assert mod(c, "m")["icon"] == look + "a.svg"

        s.write("styles/look/m/b.svg", "b")
        s.write("styles/look/m/style.json", {"icon": "b.svg", "options": {"size": 40, "on": False}})
        s.write("styles/other/m/style.json", {"options": {"size": 11}})
        soon("用户为它选用的", lambda: values(c)["size"] == 40)
        assert mod(c, "m")["icon"] == s.config + "/styles/look/m/b.svg" and values(c)["tint"] == "#111111" and values(c)["on"] is False

        s.settings({"m": {"icon": "mine.svg", "options": {"size": 50}}})
        soon("设置的", lambda: values(c)["size"] == 50)
        assert mod(c, "m")["icon"] == s.config + "/mine.svg" and values(c)["on"] is False
        assert problems(s, c) == [], problems(s, c)

        # 写错的只影响这一项
        s.settings({"m": {"icon": "no.svg", "options": {"size": 51, "shape": "oval", "colour": 1, "ratio": 1}}, "terminal": {"options": {"x": 1}},
                    "toolbr": {"icon": "mine.svg"}, "somebody": {"icon": "mine.svg"}})
        soon("写错的", lambda: values(c)["ratio"] == 1)
        assert values(c)["size"] == 40 and values(c)["shape"] == "square" and mod(c, "m")["icon"] == s.config + "/styles/look/m/b.svg"
        assert sorted(problems(s, c)) == sorted("settings.json：styles：" + p for p in (
            "m：icon：找不到文件 no.svg", "m：options：size 不能大于 50", "m：options：shape 不能是 oval，可以用 round、square",
            "m：options：不认识 colour，可以使用：on、picture、ratio、shape、size、tint", "terminal：options：“终端”没有可以调整的选项",
            "没有安装 toolbr，是不是 toolbar")), "\n".join(problems(s, c))

        # 删除以后恢复
        s.settings()
        shutil.rmtree(s.config + "/styles/look/m")
        soon("恢复成 layout 的", lambda: values(c)["size"] == 30)
        s.layout({})
        soon("恢复成 mod 的", lambda: values(c) == {k: o["default"] for k, o in OPTIONS.items()})
        assert mod(c, "m")["icon"] == s.config + "/mods/m/own.svg" and problems(s, c) == []


def test_installed_later(_):
    """mod 还没有安装时先留着，装上以后生效"""
    with Styled() as s:
        c = s.client()
        s.layout({"later": {"options": {"size": 25}}})
        s.write("styles/look/later/style.json", {"options": {"on": False}})
        soon("没有问题", lambda: problems(s, c) == [])
        s.mod("later", options=OPTIONS)
        soon("装上以后", lambda: values(c, "later").get("size") == 25)
        assert values(c, "later")["on"] is False


def test_files(_):
    """图片和样式文件的变化，写错时继续用原来的，layout 的 toolbar 中的图标，安全模式"""
    with Styled() as s:
        c = s.client()
        s.layout({"m": {"icon": "a.svg", "options": {"picture": "pic.png"}}}, toolbar=[{"mod": "m", "icon": "pic.png"}])
        button = lambda: next(b for b in c.req("catalog.get")["toolbar"] if b["mod"] == "m")["icon"]
        soon("layout 的", lambda: values(c)["picture"] != "")
        assert button() == s.config + "/layouts/look/pic.png", button()  # 说的是这个按钮，先于 styles
        versions = lambda: (mod(c, "m")["iconRevision"], mod(c, "m")["options"]["picture"]["revision"])
        before = versions()
        s.write("layouts/look/a.svg", "又画了一张")
        soon("图片变了", lambda: all(a != b for a, b in zip(versions(), before)))
        assert mod(c, "m")["revision"] and "revision" not in mod(c, "m")["options"]["size"]

        same = mod(c, "m")["revision"]
        s.write("styles/look/m/style.json", {"icon": "../../../mine.svg", "options": {"size": 33}})
        soon("用户的", lambda: values(c)["size"] == 33)
        assert button() == "" and mod(c, "m")["icon"] == s.config + "/mine.svg", (button(), mod(c, "m"))  # 用户自己选的先于按钮的
        assert mod(c, "m")["revision"] == same, "样式变化时不重新加载 mod"
        s.write("styles/look/m/style.json", "{ 1 }")
        soon("说明写错了", lambda: any("styles/look/m/style.json" in p for p in problems(s, c)))
        assert values(c)["size"] == 33
        s.write("styles/look/m/style.json", {"options": {"size": 34}, "colour": 1})
        soon("改好了", lambda: values(c)["size"] == 34)
        assert problems(s, c) == ["styles/look/m/style.json：不认识 colour，可以写的有 icon、options"], problems(s, c)

        r = c.req("catalog.get", safe=True)
        assert not [m for m in r["mods"] if m["id"] == "m"] and all("value" in o for m in r["mods"] for o in m["options"].values())


def test_save(_):
    """另存 layout：现在的样子一起写进去，设置中的不写"""
    with Styled() as s:
        c = s.client()
        s.layout({"m": {"icon": "a.svg", "options": {"size": 30, "picture": "pic.png"}}, "gone": {"icon": "a.svg"}})
        s.write("styles/look/m/style.json", {"options": {"size": 40}})
        s.settings({"m": {"options": {"on": False}}})
        soon("读到", lambda: values(c)["size"] == 40 and values(c)["on"] is False)
        now = values(c), mod(c, "m")["icon"]
        assert c.req("layout.save", name="copy")["layout"] == "copy"
        soon("换用另存的", lambda: c.req("catalog.get")["layout"]["id"] == "copy")
        assert (values(c), mod(c, "m")["icon"]) == now and problems(s, c) == [], (values(c), problems(s, c))
        s.settings(layout="copy")
        soon("设置中的不在里面", lambda: values(c)["on"] is True)
        assert values(c)["size"] == 40


if __name__ == "__main__":
    main(globals())
