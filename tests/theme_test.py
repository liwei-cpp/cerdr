"""主题：颜色的推算，谁优先，终端怎样跟着变化。用法见 protocol_lab.py。"""
import json, os, re, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import ENV, HERE, MACHINE, SERVER, OwnServer, main

BUNDLED = os.path.dirname(HERE) + "/themes"
RED = r"printf '\033[31mred\033[0m plain\n'; cat"


def bundled(name):
    with open(f"{BUNDLED}/{name}.json") as f:
        return json.loads(re.sub(r"^\s*//.*$", "", f.read(), flags=re.M))


def number(color):
    return int(color[1:7], 16)


class Themed(OwnServer):
    """remote 方式下终端在另一台机器上，颜色仍由这一台决定"""

    def start(self, **more):
        if MACHINE != "local":
            link = [sys.executable, "-I", HERE + "/delay_relay.py", "20", SERVER, "--stdio", "--dir", self.base + "/far"]
            self.more = ["--machine", "fake=" + json.dumps(link)]
        super().start(**more)

    def __exit__(self, *_):
        if MACHINE != "local":
            subprocess.run([os.path.dirname(SERVER) + "/cerdr", "stop"], env={**ENV, "CERDR_DIR": self.base + "/far"},
                           capture_output=True)
        super().__exit__()

    def set(self, c, theme, layout=None):
        """写进设置，返回得到的主题。每次都改动别的一项，因此一定会有通知"""
        self.count = getattr(self, "count", 0) + 1
        if layout is not None:
            self.write("layouts/mine.json", layout)
        self.write("settings.json", {**({} if theme is None else {"theme": theme}), **({} if layout is None else {"layout": "mine"}),
                                     "newMenu": [{"title": f"n{self.count}"}]})
        found = lambda: next((e for e in reversed(c.events) if e["t"] == "catalog.changed"
                              and e["settings"].get("newMenu", [{}])[0].get("title") == f"n{self.count}"), None)
        c.until("设置生效", found)
        self.problems = [p.replace(self.config + "/", "") for p in found()["problems"]]
        return found()["theme"]


def test_default(_):
    """没有设置时，与自带的 dark 中写的完全相同，没有多出推算的"""
    with Themed() as s:
        c = s.client()
        theme, dark = c.req("catalog.get")["theme"], bundled("dark")
        assert {k: theme[k] for k in dark} == dark
        assert theme["dark"] is True and theme["terminalFont"] == "monospace" and theme["terminalFontSize"] == 11 and theme["fontSize"] == 14
        assert set(theme) - set(dark) == {"dark", "terminalFont", "terminalFontSize", "fontSize"}, set(theme) - set(dark)


def test_spacing(_):
    """间距和圆角，面板后面和弹出内容的底色，透明度"""
    with Themed() as s:
        c = s.client()
        theme = c.req("catalog.get")["theme"]
        assert (theme["gap"], theme["radius"]) == (0, 0)
        theme = s.set(c, {"gap": 8, "radius": 500, "background": "#101820", "text": "#e0e0e0"})
        assert (theme["gap"], theme["radius"]) == (8, 40) and not s.problems, s.problems
        assert number(theme["canvas"]) < 0x101820 and theme["popup"] == theme["sidebar"] and len(theme["popup"]) == 7, theme
        assert s.set(c, {"gap": -3})["gap"] == 0

        # 透明：面板的底色一起透明，菜单和文字不透明
        theme = s.set(c, {"background": "#10182080", "text": "#e0e0e0"})
        assert theme["background"] == "#10182080" and theme["sidebar"].endswith("80") and len(theme["sidebar"]) == 9, theme
        assert theme["terminalBackground"] == "#10182080", theme["terminalBackground"]
        assert all(len(theme[k]) == 7 for k in ("canvas", "popup", "raised", "border", "text", "terminalText")), theme
        c.open("sh", "-c", RED)
        c.until("终端得到不带透明度的颜色", lambda: "red plain" in c.screen() and c.head["bg"] == 0x101820)

        # 换主题时间距和圆角保留，颜色重新推算
        given = {"theme": {"gap": 6, "radius": 5}}
        theme = s.set(c, {"background": "#ffffff"}, given)
        assert (theme["gap"], theme["radius"], theme["dark"]) == (6, 5, False) and theme["canvas"] != theme["background"], theme
        assert s.set(c, "light", given)["gap"] == 0  # 指定了整个主题，与字体相同
        theme = s.set(c, {"gap": "8"}, given)
        assert theme["gap"] == 6 and len(s.problems) == 1 and "gap" in s.problems[0], (theme["gap"], s.problems)


def test_terminal_follows(_):
    """已经显示的内容一起变化，程序询问时得到现在的颜色"""
    with Themed() as s:
        c = s.client()
        c.open("sh", "-c", RED)
        c.until("画面", lambda: "red plain" in c.screen())
        colors = lambda: (c.head["bg"], c.head["fg"], c.rows[0][1][0][3])
        before = colors()
        assert before[:2] == (0x1e1e1e, 0xd4d4d4), before

        light = s.set(c, "light")
        c.until("变成浅色", lambda: colors()[0] == 0xffffff)
        c.until("红色也变了", lambda: colors() == (0xffffff, number(light["terminalText"]), number(light["terminalColors"][1])))
        assert light["dark"] is False and light["textStrong"] == "#000000" and light["sidebar"] != "#252526"

        # 新的终端也是，不必等下一次变化
        other = s.client()
        other.open("sh", "-c", RED)
        other.until("新的终端", lambda: "red plain" in other.screen() and other.head["bg"] == 0xffffff)

        s.set(c, {"base": "light", "terminalBackground": "#102030", "terminalCursor": "#ff8800"})
        c.until("只改终端", lambda: c.head["bg"] == 0x102030 and c.head["cursor"]["color"] == 0xff8800)
        s.set(c, None)
        c.until("恢复原来的颜色", lambda: colors() == before)


def test_program_is_told(_):
    """程序能询问背景的颜色，也可以要求在深浅变化时通知它"""
    ask = r"""import os, re, sys, tty
tty.setraw(0)
def out(s): os.write(1, s.encode())
def answer(end):
    got = b""
    while not re.search(end, got): got += os.read(0, 100)
    return got.decode().replace("\033", "^")
out("\033]11;?\007"); a = answer(rb"\x07|\x1b\\")
out("\033[?996n"); b = answer(rb"n")
out("\033[?2031h" + a.strip("\007") + " " + b + "\r\n")
while True: out("told " + answer(rb"n") + "\r\n")"""
    with Themed() as s:
        c = s.client()
        c.open("python3", "-I", "-c", ask)
        c.until("回答", lambda: "rgb:1e1e/1e1e/1e1e" in c.screen() and "^[?997;1n" in c.screen())
        s.set(c, {"terminalText": "#eeeeee"})
        s.set(c, "light")
        c.until("通知", lambda: "told ^[?997;2n" in c.screen())
        s.set(c, "dark")
        c.until("再次通知", lambda: "told ^[?997;1n" in c.screen())
        assert c.screen().count("told") == 2, "只在深浅变化时通知\n" + c.screen()


def test_layers(_):
    """用户的优先，其次是 layout；改了主要的颜色时，其余的重新推算"""
    with Themed() as s:
        c = s.client()
        dark = c.req("catalog.get")["theme"]
        layout = {"theme": {"background": "#0e1426", "text": "#e8dcc0", "accent": "#c9a961", "working": "#123456", "terminalFontSize": 13}}
        t = s.set(c, None, layout)
        assert (t["background"], t["terminalBackground"], t["working"], t["terminalFontSize"]) == ("#0e1426", "#0e1426", "#123456", 13), t
        assert t["dark"] and t["sidebar"] not in ("#0e1426", dark["sidebar"]) and t["accentBackground"] != dark["accentBackground"], t
        # 用户只改一项，其余仍是 layout 的
        t = s.set(c, {"working": "#abc", "terminalFont": "Mono"}, layout)
        assert (t["working"], t["background"], t["terminalFont"], t["terminalFontSize"]) == ("#aabbcc", "#0e1426", "Mono", 13), t
        # 用户换成浅色的背景：layout 的文字会看不见，因此不用；强调色和字号仍然用
        t = s.set(c, {"background": "#fafafa"}, layout)
        assert (t["dark"], t["text"], t["accent"], t["terminalFontSize"]) == (False, "#24292f", "#c9a961", 13) and t["working"] != "#123456", t
        # 用户选了主题，就完全不用 layout 的
        t = s.set(c, "dark", layout)
        assert t == dark, t
        t = s.set(c, {"base": "light", "scrollbar": "#11223344"}, layout)
        assert t["background"] == "#ffffff" and t["scrollbar"] == "#11223344" and t["terminalFontSize"] == 11, t
        # layout 也可以写名称。安全模式只用 dark
        t = s.set(c, None, {"theme": "light"})
        assert t["background"] == "#ffffff"
        assert c.req("catalog.get", safe=True)["theme"] == dark
        assert c.req("catalog.get", safe=False)["theme"] == t


def test_own_file(_):
    """用户自己的主题文件，修改后立即生效，写坏时保留原来的"""
    with Themed() as s:
        c = s.client()
        s.write("themes/mine.json", '{ "background": "#101418", /* 深蓝 */ "accent": "#ff8800" }')
        t = s.set(c, "mine")
        assert (t["background"], t["accent"], t["text"]) == ("#101418", "#ff8800", "#d4d4d4") and s.problems == [], s.problems

        def after(what, test):
            c.until(what, lambda: any(test(e) for e in c.events if e["t"] == "catalog.changed"))
        s.write("themes/mine.json", {"background": "#201418"})
        after("修改生效", lambda e: e["theme"]["background"] == "#201418" and e["theme"]["accent"] != "#ff8800")
        s.write("themes/mine.json", '{ "background": ')
        after("说明写坏了", lambda e: any("mine.json" in p for p in e["problems"]) and e["theme"]["background"] == "#201418")
        # 与自带的同名时，使用用户的。同一处错误只说明一次
        s.write("themes/dark.json", {"background": "#111111", "x": 1})
        assert s.set(c, "dark")["background"] == "#111111" and len(s.problems) == 1, s.problems
        assert c.req("catalog.get", safe=True)["theme"]["background"] == "#1e1e1e"


def test_told_by_another(_):
    """连接过来的机器指定的颜色，不被这里别的设置盖掉；写错时不出问题"""
    with Themed() as s:
        c = s.client()
        c.open("sh", "-c", RED)
        c.until("画面", lambda: "red plain" in c.screen())
        far = {} if MACHINE == "local" else {"machine": MACHINE}
        assert c.req("term.colors", terminalText="#102030", terminalBackground="#fefefe", **far) in ({}, None)
        c.until("改用它的颜色", lambda: c.head["bg"] == 0xfefefe and c.head["fg"] == 0x102030)
        s.set(c, {"terminalFontSize": 13})
        for wrong in ({}, {"terminalText": 5, "terminalColors": "red"}, {"terminalColors": [1, "#12", None] * 200}):
            assert c.req("term.colors", **wrong, **far) in ({}, None)
        c.until("没有写对的当作黑色", lambda: c.head["bg"] == 0)
        c.req("term.colors", terminalBackground="#fefefe", **far)
        s.set(c, {"terminalFontSize": 14})
        c.to("text", text="after\r")
        c.until("画面", lambda: "after" in c.screen())
        assert c.head["bg"] == 0xfefefe, "改别的设置不影响"


def test_mistakes(_):
    with Themed() as s:
        c = s.client()
        dark = c.req("catalog.get")["theme"]
        s.write("themes/mine.json", {"base": "light", "acent": "#ffffff", "text": "white", "terminalColors": ["#000000"] * 15})
        assert s.set(c, "mine")["background"] == "#1e1e1e"  # 只写对了的有效，这里一项也没有
        assert s.problems == ["themes/mine.json：不认识 acent，是不是 accent", "themes/mine.json：text 应为颜色，例如 #1e1e1e",
                              "themes/mine.json：terminalColors 应有 16 种颜色，现在有 15 种",
                              "themes/mine.json：主题文件中不能写 base，它只用在 layout 和设置中"], s.problems
        assert s.set(c, "gone") == dark and s.problems == ["settings.json：找不到名为 gone 的主题"], s.problems
        assert s.set(c, "../layouts/main") == dark and len(s.problems) == 1, s.problems
        assert s.set(c, {"base": "gone", "fontSize": 99, "terminalFontSize": 1})["fontSize"] == 18
        assert s.set(c, 5) == dark and s.problems == ["settings.json：theme 应为文字，或者一个对象"], s.problems


def contrast(a, b):
    """网页的无障碍标准（WCAG）中的对比度，1 到 21"""
    def light(color):
        parts = [int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)]
        return sum(k * (p / 12.92 if p <= 0.04045 else ((p + 0.055) / 1.055) ** 2.4) for k, p in zip((0.2126, 0.7152, 0.0722), parts))
    x, y = sorted((light(a), light(b)))
    return (y + 0.05) / (x + 0.05)


def test_readable(_):
    """每种文字在它会出现的底色上都看得清，不论颜色是写出的还是推算的"""
    grounds = ("background", "sidebar", "input", "raised", "hover", "selected")
    colored = ("accentBackground", "noticeBackground", "warningBackground", "addedBackground", "removedBackground")
    needs = [("text", grounds + colored, 4.5), ("textStrong", grounds + colored, 4.5), ("textNote", grounds, 4),
             ("icon", grounds + ("accentBackground",), 4), ("textDim", ("background", "sidebar", "input"), 4), ("textDim", grounds + colored, 2.3),
             ("done", ("background", "sidebar", "selected"), 3), ("error", ("background", "sidebar", "selected"), 3),
             ("waiting", ("background", "sidebar", "selected"), 3), ("working", ("background", "sidebar"), 3),
             ("terminalText", ("terminalBackground", "terminalSelection"), 4.5)]
    themes = {"dark": "dark", "light": "light", "night": "night", "navy": {"background": "#0e1426", "text": "#e8dcc0", "accent": "#c9a961"},
              "black": {"background": "#000000", "text": "#ffffff", "accent": "#ff5500"},
              "paper": {"background": "#f4ecd8", "text": "#433422", "accent": "#8a5a00"}, "only": {"background": "#fdf6e3"}}
    with Themed() as s:
        c = s.client()
        wrong = []
        for name, given in themes.items():
            t = s.set(c, given)
            wrong += [f"{name}: {front} {t[front]} 在 {back} {t[back]} 上只有 {contrast(t[front], t[back]):.1f}，至少要 {least}"
                      for front, backs, least in needs for back in backs if contrast(t[front], t[back]) < least]
            # 终端的 16 种颜色。深色背景上的“黑”本来就接近背景
            assert t["dark"] or "terminalColors" in t
            wrong += [f"{name}: 终端的 {i} {x}" for i, x in enumerate(t.get("terminalColors", [])) if contrast(x, t["terminalBackground"]) < 2.9 and (i or not t["dark"])]
        assert not wrong, "\n".join(wrong)


def test_kept_when_saving(_):
    """另存为 layout 时，主题也在其中"""
    with Themed() as s:
        c = s.client()
        s.set(c, None, {"theme": "light"})
        assert c.req("layout.save", name="copy") == {"layout": "copy"}
        with open(s.config + "/layouts/copy.json") as f:
            assert json.load(f)["theme"] == "light"


if __name__ == "__main__":
    main(globals())
