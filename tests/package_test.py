"""从 git 仓库安装、更新、退回和卸载 mod 与 layout。设计见 docs/mod-design.md 第 9 节“安装、更新和退回”"""
import json, os, shutil, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, Repo, main, soon

QML = "import Cerdr\nPanel {}\n"


def put(repo, folder, id_, text=QML, **more):
    at = folder + "/" if folder else ""
    repo.write(at + "mod.json", json.dumps({"id": id_, "title": id_, "main": "Main.qml", **more}, ensure_ascii=False))
    repo.write(at + "Main.qml", text)


def look(c, *from_, latest=False):
    r = c.req("package.look", **{"from": [{"from": f, "latest": latest} for f in from_]})
    return {(f["kind"], f["id"]): f for f in r["found"]}, {f["from"]: f["message"] for f in r["failed"]}


def install(c, *found):
    return c.req("package.install", items=[{k: f[k] for k in ("kind", "id", "from", "commit", "version") if k in f} for f in found])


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
            assert message.startswith(f"不能取得 {s.base}/plain：") and ("git repository" in message or "git 仓库" in message), message
            assert "fatal" not in message and "致命" not in message, message
        one = found["mod", "one"]
        assert one["title"] == "译过的" and one["description"] == "做一件事" and one["state"] == "new" and "problem" not in one, one
        assert one["from"] == r.folder + "#mods/one" and len(one["commit"]) == 40 and len(one["date"]) == 10, one
        assert "需要接口 1.9" in found["mod", "new"]["problem"] and "不能读取" in found["mod", "bad"]["problem"]
        assert not os.path.exists(s.config + "/mods/one"), "只是查看"

        got = install(c, one, found["layout", "wide"], found["mod", "new"])
        assert got["installed"] == [{"kind": "mod", "id": "one"}, {"kind": "layout", "id": "wide"}], got
        assert [(f["id"], "需要接口 1.9" in f["message"]) for f in got["failed"]] == [("new", True)], got
        # 两个目录各自变化，后台程序可能分两次读取
        soon("可以使用", lambda: "one" in mods(c) and any(l["id"] == "wide" for l in c.req("catalog.get")["layouts"]))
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
        again = c.req("package.look", cached=True, **{"from": [{"from": r.folder}]})["found"]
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


def tag(r, name, *more):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.com", "-C", r.folder, "tag", *more, name], check=True)


def test_released(_):
    """有版本标签时默认用最新的标签；更新跟着安装时的选择走；换成另一种"""
    with OwnServer() as s:
        c, r = s.client(), many(s)
        main_ = s.config + "/mods/one/Main.qml"
        def edit(word):
            r.write("mods/one/Main.qml", QML + f"// {word}\n")
            r.commit()
        def sources(latest=False):
            return c.req("package.look", **{"from": [{"from": r.folder, "latest": latest}]})["sources"]
        def one(latest=False):
            return look(c, r.folder, latest=latest)[0]["mod", "one"]
        def cached(latest=False):
            return next(f for f in c.req("package.look", cached=True, **{"from": [{"from": r.folder, "latest": latest}]})["found"] if f["id"] == "one")
        branch = subprocess.run(["git", "-C", r.folder, "symbolic-ref", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()

        # 没有版本标签时跟着分支，这几种都不算
        for name in ("v2.0.0-beta", "latest", "v3", "note/v4.0"):
            tag(r, name)
        assert sources() == [{"from": r.folder, "version": "", "branch": branch}], sources()
        assert "version" not in one() and install(c, one())["failed"] == [] and "version" not in have(c)["mod", "one"]

        # 有了以后，按数字的大小选，不是按字母。同名的分支不算。已经安装的仍然跟着分支
        edit("稳定的")
        tag(r, "v0.9.0")
        tag(r, "v0.10", "-a", "-m", "带说明的")
        edit("还没有做完")
        subprocess.run(["git", "-C", r.folder, "branch", "v0.10"], check=True)
        assert sources() == sources(True) == [{"from": r.folder, "version": "v0.10", "branch": branch}], sources()
        stable, newest = one(), one(True)
        assert stable["version"] == "v0.10" and stable["state"] == "switch", stable
        assert "version" not in newest and newest["state"] == "update" and newest["commit"] != stable["commit"], newest
        assert cached()["version"] == "v0.10" and "version" not in cached(True)

        # 换成稳定版，以后只在有新的稳定版时更新
        assert install(c, stable)["failed"] == [] and "稳定的" in read(main_)
        assert have(c)["mod", "one"]["version"] == "v0.10" and one()["state"] == "same" and one(True)["state"] == "switch"
        edit("又改了")
        assert one()["state"] == "same"
        seen = one()
        tag(r, "v1.0.0")
        now = one()
        assert now["version"] == "v1.0.0" and now["state"] == "update"
        assert install(c, seen)["failed"][0]["message"].startswith("仓库里的内容又变了"), "只装用户看到的"
        assert install(c, now)["failed"] == [] and "又改了" in read(main_)
        assert look(c, r.folder)[0]["mod", "two"]["state"] == "new"

        # 内容相同时换成跟着分支：只改记录，上一版还在
        with open(s.config + "/mods/one/mine.txt", "w") as f:
            f.write("自己加的")
        assert one(True)["state"] == "switch" and install(c, one(True))["failed"] == []
        assert "version" not in have(c)["mod", "one"] and os.path.exists(s.config + "/mods/one/mine.txt")
        assert one(True)["state"] == "same" and one()["state"] == "switch"
        assert c.req("package.swap", kind="mod", id="one") == {} and have(c)["mod", "one"]["version"] == "v0.10"

        # 别的没有变时，新的稳定版不算它的更新
        assert install(c, one())["failed"] == []
        r.write("mods/two/more", "x")
        r.commit()
        tag(r, "1.1")
        assert one()["version"] == "1.1" and one()["state"] == "same"

        # layout 缺少的用稳定版
        edit("没有发布的")
        s.write("layouts/full.json", {"mods": {"two": r.folder + "#mods/two"}})
        soon("读到", lambda: any(l["id"] == "full" for l in c.req("catalog.get")["layouts"]))
        assert c.req("layout.install", name="full", mods=["two"]) == {"installed": ["two"], "failed": []}
        assert have(c)["mod", "two"]["version"] == "1.1"

        # 标签都去掉以后，不会自己换成跟着分支
        names = subprocess.run(["git", "-C", r.folder, "tag"], capture_output=True, text=True).stdout.split()
        subprocess.run(["git", "-C", r.folder, "tag", "-d", *names], check=True, capture_output=True)
        assert sources()[0]["version"] == "" and one()["state"] == "switch" and "version" not in cached()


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
