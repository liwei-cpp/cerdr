"""接口的版本：不能用的 mod 和 layout 不使用，并说明应当更新哪一边。用法见 protocol_lab.py。"""
import json, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from interface_check import judge
from protocol_lab import OwnServer, Repo, main, mod_panels, soon

QML = "import Cerdr\nPanel {}\n"


def mod(s, id_, cerdr=None, **more):
    s.write(f"mods/{id_}/Main.qml", QML)
    s.write(f"mods/{id_}/mod.json", {"id": id_, "title": id_, "main": "Main.qml", **({} if cerdr is None else {"cerdr": cerdr}), **more})


def catalog(s, c):
    got = c.req("catalog.get")
    return {m["id"] for m in got["mods"]}, [p.replace(s.config + "/", "") for p in got["problems"]], got


def test_mods(_):
    """能用的照常，不能用的说明原因，改由别的 mod 做"""
    with OwnServer() as s:
        c = s.client()
        mod(s, "plain")
        mod(s, "same", "1.0", provides=["diff.view"])
        soon("读到", lambda: {"plain", "same"} <= catalog(s, c)[0])
        assert catalog(s, c)[1] == []
        w = c.req("workspace.create", folder="/tmp", cols=60, rows=10)["workspace"]

        def opened():
            call = c.req("call.start", function="diff.view", input={"repo": "/tmp"}, workspace=w)["call"]
            panel, used = next((id_, p["mod"]) for id_, p in mod_panels(c, w).items() if p["call"] == call)
            c.req("panel.close", panel=panel)
            return used

        assert opened() == "same"
        for given, says in [("1.7", "需要接口 1.7，这里的 cerdr 只有 1.0，请更新 cerdr"), ("2.0", "需要接口 2.0"), ("0.9", "应写明接口的版本"),
                            ("1", "应写明接口的版本"), ("1.x", "应写明接口的版本"), (1.0, "应写明接口的版本"), ("99999999999.0", "应写明接口的版本")]:
            # 也不继续使用原来的：文件已经换掉了。别的字段是新版本才有的，不再逐个指出
            mod(s, "same", given, provides=["diff.view"], future=[1])
            soon(f"{given} 不能用", lambda: "same" not in catalog(s, c)[0] and any(says in p for p in catalog(s, c)[1]))
            [one] = catalog(s, c)[1]
            assert one.startswith("mods/same/mod.json："), one
        assert opened() == "review", "换成自带的"
        mod(s, "same", "1.0", provides=["diff.view"])
        soon("改好以后又能用", lambda: "same" in catalog(s, c)[0] and catalog(s, c)[1] == [])


def test_layouts(_):
    """不能用的 layout 在列表中说明；正在使用的继续用原来的，下次启动时换成默认的"""
    with OwnServer() as s:
        c = s.client()
        s.write("layouts/good.json", {"cerdr": "1.0", "title": "好的", "theme": {"gap": 3}})
        s.write("layouts/new/layout.json", {"cerdr": "1.3", "title": "新的", "future": {}, "options": 5})
        of = lambda: {l["id"]: l["problem"] for l in c.req("catalog.get")["layouts"]}
        soon("读到", lambda: {"good", "new"} <= set(of()))
        assert of()["good"] == "" and "需要接口 1.3" in of()["new"], of()
        assert catalog(s, c)[1] == [], "没有使用的只在列表中说明"
        assert "需要接口 1.3" in c.req("layout.use", name="new")["message"]
        assert c.req("layout.use", name="good") == {}
        soon("换用", lambda: catalog(s, c)[2]["layout"]["id"] == "good")
        s.write("layouts/good.json", {"cerdr": "2.0", "title": "好的", "theme": {"gap": 9}})
        soon("说明", lambda: any("需要接口 2.0" in p for p in catalog(s, c)[1]))
        got = catalog(s, c)[2]
        assert got["layout"]["id"] == "good" and got["theme"]["gap"] == 3, "继续用原来的"
        s.restart()
        c = s.client()
        got = catalog(s, c)
        assert got[2]["layout"]["id"] == "main" and len(got[1]) == 1 and "需要接口 2.0" in got[1][0], got[1]


def test_save_and_install(_):
    """另存的 layout 写明现在的版本；取得的 mod 不能用时不安装"""
    with OwnServer() as s:
        c = s.client()
        assert c.req("layout.save", name="mine") == {"layout": "mine"}
        assert json.load(open(s.config + "/layouts/mine.json"))["cerdr"] == "1.0"
        repo = Repo(s.base + "/repo")
        for id_, cerdr in [("right", "1.0"), ("later", "1.4")]:
            repo.write(f"{id_}/mod.json", json.dumps({"id": id_, "cerdr": cerdr, "title": id_, "main": "Main.qml"}))
            repo.write(f"{id_}/Main.qml", QML)
        repo.commit()
        s.write("layouts/full.json", {"mods": {id_: f"{repo.folder}#{id_}" for id_ in ("right", "later")}})
        soon("读到", lambda: any(l["id"] == "full" for l in c.req("catalog.get")["layouts"]))
        got = c.req("layout.install", name="full", mods=["right", "later"])
        assert got["installed"] == ["right"] and [f["mod"] for f in got["failed"]] == ["later"], got
        assert "需要接口 1.4，这里的 cerdr 只有 1.0，请更新 cerdr" in got["failed"][0]["message"], got
        assert os.listdir(s.config + "/mods") == ["right"]


def test_judge(_):
    """发布以后，接口有变化时提醒改版本"""
    was = {"功能 a", "功能 a 输入 x path 必须写", "功能 a 输入 y int 可以不写"}
    assert judge((1, 0), (1, 0), was, was) == []
    more = was | {"功能 a 输入 z int 可以不写", "功能 b", "功能 b 输入 q int 必须写"}
    assert "小号" in judge((1, 0), (1, 0), was, more)[0] and judge((1, 1), (1, 0), was, more) == []
    for broken in (was - {"功能 a 输入 y int 可以不写"}, was | {"功能 a 输入 z int 必须写"}):
        assert "大号" in judge((1, 1), (1, 0), was, broken)[0] and judge((2, 0), (1, 0), was, broken) == []
    assert judge((1, 0), (1, 1), was, was)


if __name__ == "__main__":
    main(globals())
