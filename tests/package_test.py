"""从 git 仓库安装、更新、退回和卸载 mod 与 layout。设计见 docs/mod-design.md 第 9 节“安装、更新和退回”"""
import json, os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, Repo, main, soon

QML = "import Cerdr\nPanel {}\n"


def put(repo, folder, id_, text=QML, **more):
    at = folder + "/" if folder else ""
    repo.write(at + "mod.json", json.dumps({"id": id_, "title": id_, "main": "Main.qml", **more}, ensure_ascii=False))
    repo.write(at + "Main.qml", text)


def look(c, *from_):
    r = c.req("package.look", **{"from": list(from_)})
    return {(f["kind"], f["id"]): f for f in r["found"]}, {f["from"]: f["message"] for f in r["failed"]}


def install(c, *found):
    return c.req("package.install", items=[{k: f[k] for k in ("kind", "id", "from", "commit")} for f in found])


def have(c):
    return {(p["kind"], p["id"]): p for p in c.req("package.list")["packages"]}


def mods(c):
    return {m["id"] for m in c.req("catalog.get")["mods"]}


def read(path):
    with open(path) as f:
        return f.read()


def many(s):
    """一个仓库，有几个 mod 和 layout"""
    r = Repo(s.base + "/many")
    put(r, "mods/one", "one", title="第一个", description="做一件事")
    r.write("mods/one/i18n/zh.json", json.dumps({"第一个": "译过的"}))
    put(r, "mods/two", "two")
    put(r, "mods/new", "new", cerdr="1.9")
    r.write("mods/bad/mod.json", "{")
    r.write("layouts/wide/layout.json", json.dumps({"title": "宽", "mods": {"two": r.folder + "#mods/two"}}))
    r.write("layouts/wide/a.svg", "<svg/>")
    r.write("a/b/c/d/mod.json", "{}")  # 太深
    r.write(".hidden/mod.json", "{}")
    r.commit()
    return r


def test_look_and_install(_):
    """列出仓库里的，只安装选中的"""
    with OwnServer() as s:
        c, r = s.client(), many(s)
        assert have(c) == {}
        found, failed = look(c, r.folder, s.base + "/gone", " ")
        assert set(found) == {("mod", "one"), ("mod", "two"), ("mod", "new"), ("mod", "bad"), ("layout", "wide")}, found
        assert set(failed) == {s.base + "/gone", " "} and failed[s.base + "/gone"] == f"不能取得 {s.base}/gone：没有这个目录", failed
        os.mkdir(s.base + "/plain")  # git 的第一个错误才是原因，它用哪种语言由系统决定
        for system in ("zh_CN.UTF-8", "C.UTF-8"):
            s.restart(LANGUAGE="", LC_ALL=system)
            c = s.client()
            c.req("catalog.get", language="zh")
            message = look(c, s.base + "/plain")[1][s.base + "/plain"]
            assert message.startswith(f"不能取得 {s.base}/plain：") and ("does not exist" in message or "不存在" in message), message
            assert "fatal" not in message and "致命" not in message, message
        one = found["mod", "one"]
        assert one["title"] == "译过的" and one["description"] == "做一件事" and one["state"] == "new" and "problem" not in one, one
        assert one["from"] == r.folder + "#mods/one" and len(one["commit"]) == 40 and len(one["date"]) == 10, one
        assert "需要接口 1.9" in found["mod", "new"]["problem"] and "不能读取" in found["mod", "bad"]["problem"]
        assert not os.path.exists(s.config + "/mods/one"), "只是查看"

        got = install(c, one, found["layout", "wide"], found["mod", "new"])
        assert got["installed"] == [{"kind": "mod", "id": "one"}, {"kind": "layout", "id": "wide"}], got
        assert [(f["id"], "需要接口 1.9" in f["message"]) for f in got["failed"]] == [("new", True)], got
        soon("可以使用", lambda: "one" in mods(c))
        assert sorted(os.listdir(s.config + "/mods")) == ["one"] and os.listdir(s.config + "/layouts") == ["wide"]
        assert os.path.exists(s.config + "/layouts/wide/a.svg")
        layout = next(l for l in c.req("catalog.get")["layouts"] if l["id"] == "wide")
        assert [m["mod"] for m in layout["missing"]] == ["two"] and c.req("catalog.get")["layout"]["id"] == "main", "不自动换用"
        assert {k: v["state"] for k, v in look(c, r.folder)[0].items()}["mod", "one"] == "same"

        # 用子目录的地址；从那里安装的写法相同
        found, _failed = look(c, r.folder + "/#mods/two")
        assert list(found) == [("mod", "two")] and found["mod", "two"]["from"] == r.folder + "#mods/two"
        assert "不在仓库里" in look(c, r.folder + "#../x")[1][r.folder + "#../x"]
        assert "没有 mod 和 layout" in look(c, r.folder + "#src")[1][r.folder + "#src"]
        for wrong in ("http://localhost/x", "ext::sh -c id", "-x"):
            assert look(c, wrong)[1].keys() == {wrong}, wrong


def test_update(_):
    """只有自己的内容变了才算有更新；更新、退回，再换回来"""
    with OwnServer() as s:
        c, r = s.client(), many(s)
        found, _failed = look(c, r.folder)
        install(c, found["mod", "one"], found["mod", "two"])
        main_ = s.config + "/mods/one/Main.qml"
        soon("可以使用", lambda: {"one", "two"} <= mods(c))
        assert "previous" not in have(c)["mod", "one"]

        r.write("mods/one/Main.qml", QML + "// 新的\n")
        r.commit()
        again = c.req("package.look", cached=True, **{"from": [r.folder]})["found"]
        assert {f["id"]: f["state"] for f in again}["one"] == "same", "不联网时看不到"
        old, (found, _failed) = found, look(c, r.folder)
        assert found["mod", "one"]["state"] == "update" and found["mod", "two"]["state"] == "same"
        assert install(c, old["mod", "one"])["failed"][0]["message"].startswith("仓库里的内容又变了"), "只装用户看到的"
        assert read(main_) == QML
        with open(s.config + "/mods/one/mine.txt", "w") as f:
            f.write("自己加的")
        assert install(c, found["mod", "one"])["failed"] == []
        assert "新的" in read(main_) and not os.path.exists(s.config + "/mods/one/mine.txt")
        assert have(c)["mod", "one"]["previous"]["problem"] == "" and "previous" not in have(c)["mod", "two"]
        assert sorted(os.listdir(s.config + "/mods")) == [".old-one", "one", "two"]

        assert c.req("package.swap", kind="mod", id="one") == {}
        assert read(main_) == QML and read(s.config + "/mods/one/mine.txt") == "自己加的", "连自己修改的都在"
        assert look(c, r.folder)[0]["mod", "one"]["state"] == "update"
        assert c.req("package.swap", kind="mod", id="one") == {} and "新的" in read(main_)
        assert "没有留下" in c.req("package.swap", kind="mod", id="two")["message"]
        with open(s.config + "/mods/.old-one/mod.json", "w") as f:
            json.dump({"id": "one", "title": "one", "main": "Main.qml", "cerdr": "2.0"}, f)
        assert "接口 2.0" in have(c)["mod", "one"]["previous"]["problem"]
        assert "接口 2.0" in c.req("package.swap", kind="mod", id="one")["message"] and "新的" in read(main_)

        # 换了需要新接口的以后不更新，继续用原来的
        put(r, "mods/one", "one", cerdr="1.9")
        r.commit()
        one = look(c, r.folder)[0]["mod", "one"]
        assert one["state"] == "update" and "需要接口 1.9" in one["problem"] and len(install(c, one)["failed"]) == 1
        assert "新的" in read(main_)


def test_own(_):
    """用户自己放的不更新、不卸载；换掉以后还能换回来"""
    with OwnServer() as s:
        s.mod("one", description="自己的")
        s.write("layouts/wide.json", {"title": "自己的宽"})
        c, r = s.client(), many(s)
        soon("读到", lambda: "one" in mods(c))
        mine = have(c)
        assert mine["mod", "one"]["description"] == "自己的" and "from" not in mine["mod", "one"], mine
        assert mine["layout", "wide"]["title"] == "自己的宽"
        assert "不是在这里安装的" in c.req("package.remove", kind="mod", id="one")["message"]
        found, _failed = look(c, r.folder)
        assert found["mod", "one"]["state"] == "other" and "先给它改名" in found["layout", "wide"]["problem"]
        assert len(install(c, found["layout", "wide"])["failed"]) == 1
        assert install(c, found["mod", "one"])["failed"] == []
        assert have(c)["mod", "one"]["from"] == r.folder + "#mods/one"
        assert c.req("package.swap", kind="mod", id="one") == {} and "from" not in have(c)["mod", "one"]


def test_remove(_):
    """卸载时连同上一版；正在使用的 layout 不能卸载"""
    with OwnServer() as s:
        c, r = s.client(), many(s)
        found, _failed = look(c, r.folder)
        install(c, found["mod", "one"], found["layout", "wide"])
        r.write("mods/one/x", "x")
        r.commit()
        install(c, look(c, r.folder)[0]["mod", "one"])
        soon("可以使用", lambda: "one" in mods(c) and any(l["id"] == "wide" for l in c.req("catalog.get")["layouts"]))
        assert c.req("layout.use", name="wide") == {}
        soon("换用", lambda: c.req("catalog.get")["layout"]["id"] == "wide")
        assert c.req("package.remove", kind="layout", id="wide")["code"] == "in_use"
        assert c.req("layout.use", name="main") == {}
        soon("换回", lambda: c.req("catalog.get")["layout"]["id"] == "main")
        for kind, id_ in (("layout", "wide"), ("mod", "one")):
            assert c.req("package.remove", kind=kind, id=id_) == {}
        assert os.listdir(s.config + "/mods") == [] and os.listdir(s.config + "/layouts") == [] and have(c) == {}
        soon("没有了", lambda: "one" not in mods(c))


def test_safe(_):
    """仓库里的链接不能改到别处的文件；名称不能指到别处"""
    with OwnServer() as s:
        c, r = s.client(), Repo(s.base + "/bad")
        victim = s.base + "/victim"
        with open(victim, "w") as f:
            f.write("原来的")
        put(r, "", "root")
        os.symlink(victim, r.folder + "/.source.json")
        os.symlink("/", r.folder + "/all")
        r.commit()
        found, _failed = look(c, r.folder)
        assert list(found) == [("mod", "root")] and found["mod", "root"]["from"] == r.folder
        assert install(c, found["mod", "root"])["failed"] == []
        assert read(victim) == "原来的" and not os.path.islink(s.config + "/mods/root/.source.json")
        assert not os.path.exists(s.config + "/mods/root/.git") and os.path.islink(s.config + "/mods/root/all")
        for id_ in ("../x", ".x", ""):
            assert "不能用作名称" in c.req("package.remove", kind="mod", id=id_)["message"], id_
        put(r, "", "../../escaped")
        r.commit()
        bad = look(c, r.folder)[0]["mod", "../../escaped"]
        assert "不能用作名称" in bad["problem"] and len(install(c, bad)["failed"]) == 1
        # 换成别的仓库以后，下载过的那一份也跟着变
        shutil.rmtree(r.folder)
        put(Repo(r.folder), "", "root")
        assert "problem" not in look(c, r.folder)[1]


def test_missing(_):
    """安装 layout 缺少的 mod 时也记下来源；更新以后不能用的，可以这样换掉"""
    with OwnServer() as s:
        c, r = s.client(), many(s)
        s.write("layouts/full.json", {"mods": {"two": r.folder + "#mods/two"}})
        soon("读到", lambda: any(l["id"] == "full" for l in c.req("catalog.get")["layouts"]))
        assert c.req("layout.install", name="full", mods=["two"]) == {"installed": ["two"], "failed": []}
        assert have(c)["mod", "two"]["from"] == r.folder + "#mods/two"
        assert look(c, r.folder)[0]["mod", "two"]["state"] == "same"


if __name__ == "__main__":
    main(globals())
