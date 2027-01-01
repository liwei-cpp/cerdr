"""git worktree 的测试：新建、复制 git 不管的文件，记录每个工作区用过哪些，以及清理。用法见 protocol_lab.py。"""
import os, subprocess, sys, tempfile, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import CLEANUP, ENV, MACHINE, Lab, OwnServer, Repo, main, soon


def new_repo(name):
    base = tempfile.mkdtemp(prefix="cerdr-test-")
    CLEANUP.append(base)
    return Repo(f"{base}/{name}")


def inside(path):
    """其中的全部文件，不包括 .git"""
    return {os.path.relpath(f"{d}/{f}", path) for d, _, files in os.walk(path) for f in files if f != ".git"}


def used(c, workspace):
    w = next(w for w in c.req("workspace.list")["workspaces"] if w["workspace"] == workspace)
    return [os.path.basename(t["path"]) for t in w["worktrees"]]


def test_look(new):
    c, r = new(), new_repo("look")
    look = lambda folder: c.req("worktree.look", machine=MACHINE, folder=folder)
    here = {"repo": r.folder, "branch": "main", "project": r.folder}
    assert look(r.folder) == here | {"changes": 0}, look(r.folder)
    r.write("src/a.txt", "b\n")
    r.write("new.txt")
    assert look(r.folder + "/src/") == here | {"changes": 2}
    assert look(os.path.dirname(r.folder))["repo"] == ""
    assert look(r.folder + "/none")["code"] == "no_folder"


def test_create(new):
    c, r = new(), new_repo("create")
    make = lambda folder=r.folder, **p: c.req("worktree.create", machine=MACHINE, folder=folder, **p)
    # 从现在的提交开始，没有提交的改动不带过去，原来的目录不变
    r.write("src/b.txt", "已经提交\n")
    r.commit()
    r.write("src/a.txt", "还没有提交\n")
    a = make()
    assert a["branch"] == "work-1" and a["path"].endswith("/worktrees/create/work-1"), a
    assert a["folder"] == a["path"] and a["project"] == r.folder and a["note"] == "", a
    assert inside(a["path"]) == {"src/a.txt", "src/b.txt"}
    assert r.git("status", "--porcelain", cwd=a["path"]) == "" and r.git("status", "--porcelain") == "M src/a.txt"
    assert r.git("branch", "--show-current") == "main"
    # 在子目录中时进入同一个子目录；名称中的 / 不产生多层目录
    b = make(r.folder + "/src/../src", branch="登录/页面")
    assert b["folder"] == b["path"] + "/src" and b["path"].endswith("/create/登录-页面"), b
    # 从 worktree 里再新建的属于同一个项目
    assert make(b["folder"])["path"].endswith("/create/work-2")
    # 已有的分支直接取出
    r.git("branch", "old", "HEAD~1")
    old = make(branch="old")
    assert inside(old["path"]) == {"src/a.txt"} and r.git("branch", "--show-current", cwd=old["path"]) == "old"
    again = make(branch="old")
    assert again["code"] == "branch_in_use" and old["path"] in again["message"], again
    assert make(branch="main")["code"] == "branch_in_use"
    for bad in ("a b", "-b", "a..b", "a.lock"):
        assert make(branch=bad)["code"] == "bad_branch", bad
    assert make(os.path.dirname(r.folder))["code"] == "no_repo"
    empty = os.path.dirname(r.folder) + "/empty"
    os.mkdir(empty)
    r.git("init", "-q", cwd=empty)
    assert make(empty)["code"] == "no_commit"
    # 同时新建几个，自动取的名字不重复
    others = [new() for _ in range(3)]
    for o in others:
        o.send(t="req", id=1, m="worktree.create", p={"machine": MACHINE, "folder": r.folder})
    names = set()
    for o in others:
        while (m := o.recv(10))["t"] != "res":
            pass
        names.add(m["ok"]["branch"])
    assert names == {"work-3", "work-4", "work-5"}, names


def test_copy_ignored(new):
    """.worktreeinclude 列出的、git 忽略的内容，规则与 Claude Code 相同"""
    c, r = new(), new_repo("copy")
    r.write(".gitignore", ".env\n*.log\nnode_modules/\nvendor/\n.claude/\n/tool/\nmixed/*.key\n")
    r.write("mixed/tracked.txt")
    r.commit()
    ignored = [".env", "sub/.env", "a.log", "数 据.log", "node_modules/p/.env", "node_modules/p/config.json",
               "vendor/x/config.json", "vendor/x/other.json", ".claude/skills/one.md", ".claude/settings.local.json",
               "tool/bin/run", "tool/lib/q", "mixed/1.key"]
    for path in ignored + ["new.txt"]:
        r.write(path, path)
    os.chmod(r.folder + "/tool/bin/run", 0o755)
    make = lambda: c.req("worktree.create", machine=MACHINE, folder=r.folder)
    plain = {".gitignore", "src/a.txt", "mixed/tracked.txt"}
    assert inside(make()["path"]) == plain
    r.write(".worktreeinclude", "# 说明\n.env\n*.log\n!a.log\n**/config.json\nvendor/**/config.json\n"
                                "**/.claude/skills/*.md\n/tool/\nmixed/\nnew.txt\nsrc/a.txt\n")
    a = make()
    assert a["note"] == "" and inside(a["path"]) - plain == {
        ".env", "sub/.env", "数 据.log", "vendor/x/config.json", ".claude/skills/one.md", "tool/bin/run", "tool/lib/q", "mixed/1.key"}, a
    assert os.access(a["path"] + "/tool/bin/run", os.X_OK)
    with open(a["path"] + "/sub/.env") as f:
        assert f.read() == "sub/.env"
    # 没有复制成功时仍然可以使用
    if os.getuid() != 0:
        os.chmod(r.folder + "/.env", 0)
        b = make()
        assert ".worktreeinclude" in b["note"] and "src/a.txt" in inside(b["path"]), b


def test_workspace(new):
    """新建工作区时一起新建 worktree，在其中打开终端"""
    c, r = new(), new_repo("space")
    make = lambda **p: c.req("workspace.create", machine=MACHINE, folder=r.folder + "/src", argv=["sleep", "60"], cols=60, rows=10, **p)
    w = make(worktree={"branch": "login"})
    [tree] = w["worktrees"]
    assert tree == {"machine": MACHINE, "path": tree["path"], "project": r.folder}, w
    assert w["folder"] == tree["path"] + "/src" and tree["path"].endswith("/space/login") and "note" not in w, w
    c.term = w["panels"][0]["input"]["term"]
    c.until("终端在其中", lambda: c.info().get("cwd") == w["folder"] and c.info().get("branch") == "login")
    assert c.info()["project"] == r.folder
    # 不能新建时没有留下工作区，说明原因
    count = len(c.req("workspace.list")["workspaces"])
    assert make(worktree={"branch": "login"})["code"] == "branch_in_use"
    assert make(worktree={"branch": "a b"})["code"] == "bad_branch"
    assert len(c.req("workspace.list")["workspaces"]) <= count
    assert make()["worktrees"] == []


def test_folder_setting(_):
    r = new_repo("setting")
    with OwnServer() as s:
        # 经过符号链接时，新建的和终端报告的是同一个
        os.mkdir(s.base + "/disk")
        os.symlink(s.base + "/disk", s.base + "/elsewhere")
        s.write("settings.json", {"worktreeFolder": s.base + "/elsewhere/"})
        c = s.client()
        soon("读取设置", lambda: "worktreeFolder" in c.req("catalog.get")["settings"])
        w = c.req("workspace.create", folder=r.folder, argv=["sleep", "60"], worktree={})
        assert w["folder"] == s.base + "/disk/setting/work-1", w
        c.term = w["panels"][0]["input"]["term"]
        c.until("终端在其中", lambda: c.info().get("branch") == "work-1")
        assert used(c, w["workspace"]) == ["work-1"], used(c, w["workspace"])
        s.write("settings.json", {"worktreeFolder": "trees"})
        soon("说明问题", lambda: any("worktreeFolder" in p for p in c.req("catalog.get")["problems"]))
        assert c.req("worktree.create", folder=r.folder)["path"] == s.base + "/state/worktrees/setting/work-2"


def test_remembered(_):
    """工作区记住用过的 worktree，不论由谁新建，重启后仍在"""
    r = new_repo("app")
    trees = {name: f"{r.folder}/{path}" for name, path in
             {"foo": ".claude/worktrees/foo", "agent-1": ".claude/worktrees/agent-1", "mine": "../mine"}.items()}
    for name, path in trees.items():
        r.git("worktree", "add", "-q", "-b", name, path)
    with Lab() as s:
        w, term = s.shell(folder=r.folder)
        other, _ = s.shell()
        assert used(s.c, w) == []
        for name in ("foo", "mine"):
            s.type(term, "cd " + trees[name], name)
            soon("进入过 " + name, lambda: name in used(s.c, w))
        s.type(term, "cd " + r.folder, "app")
        # 子 agent 使用的，终端没有进入。hook 不能输出任何内容
        s.type(term, "claude", "is new")
        for folder in (trees["agent-1"] + "/src", trees["foo"], r.folder, "/"):
            s.type(term, "sub " + folder, f"sub [] {folder}")
        everything = ["foo", "mine", "agent-1"]
        assert used(s.c, w) == everything, used(s.c, w)
        assert used(s.c, other) == []
        # 子 agent 没有改动时，它的 worktree 会自动删除。记录新的时去掉已经不在的
        r.git("worktree", "remove", trees["agent-1"])
        r.git("worktree", "add", "-q", "-b", "agent-2", ".claude/worktrees/agent-2")
        s.type(term, "sub " + r.folder + "/.claude/worktrees/agent-2", "agent-2")
        everything = ["foo", "mine", "agent-2"]
        soon("去掉不在的", lambda: used(s.c, w) == everything)
        # 不在这个终端里的程序不能报告
        report = s.c.req("term.worktree", term=term, terminal=1, path="/x", project="/y")
        assert report["code"] == "bad_request", report

        s.again()
        assert used(s.c, s.spaces()[0]["workspace"]) == everything
        # 以前保存的文件里没有这一项
        s.end()
        file = s.base + "/state/workspaces.json"
        with open(file) as f:
            text = f.read()
        assert '"worktrees"' in text
        with open(file, "w") as f:
            f.write(text.replace('"worktrees"', '"unknown"'))
        s.again()
        assert len(s.spaces()) == 2
        # 终端可能恢复到几秒以前所在的 worktree，那是重新记下的
        assert not {"foo", "agent-2"} & set(used(s.c, s.spaces()[0]["workspace"]))


def claude_lock(pid, start=None):
    """Claude Code 锁住自己正在用的，说明的格式是这样"""
    if start is None:
        with open(f"/proc/{pid}/stat") as f:
            start = f.read().rpartition(")")[2].split()[19]
    return f"claude session x (pid {pid} start {start})"


def with_module(r, worktree):
    """在这个 worktree 里加入子模块，其中有一个还没有推送的提交，其余的都已经合并"""
    lib = os.path.realpath(r.folder + "/..") + "/lib.git"
    r.git("init", "-q", "--bare", lib)
    r.git("push", "-q", lib, "main")
    r.git("-c", "protocol.file.allow=always", "submodule", "--quiet", "add", "-b", "main", lib, "lib", cwd=worktree)
    with open(worktree + "/lib/b.txt", "w") as f:
        f.write("b")
    r.git("add", "-A", cwd=worktree + "/lib")
    r.git("commit", "-q", "-m", "only here", cwd=worktree + "/lib")
    r.git("add", "-A", cwd=worktree)
    r.git("commit", "-q", "-m", "lib", cwd=worktree)
    r.git("update-ref", "refs/remotes/origin/inside", "inside")


def test_list(new):
    """一个项目的全部 worktree：由谁新建，会丢失什么，谁在使用"""
    c, r = new(), new_repo("list")
    make = lambda branch: c.req("worktree.create", machine=MACHINE, folder=r.folder, branch=branch)["path"]
    listed = lambda: {os.path.basename(t["path"]): t for t in c.req("worktree.list", machine=MACHINE, folder=r.folder)["worktrees"]}
    assert listed() == {} and c.req("worktree.list", machine=MACHINE, folder=os.path.dirname(r.folder))["code"] == "no_repo"
    trees = {name: make(name) for name in ("clean", "dirty", "ahead", "same", "pushed", "busy", "gone", "inside")}
    for name, path in (("mine", "../mine"), ("foo", ".claude/worktrees/foo"), ("kept", "../kept")):
        r.git("worktree", "add", "-q", "-b", "worktree-" + name, path)
        trees[name] = os.path.realpath(f"{r.folder}/{path}")
    r.git("worktree", "add", "-q", "--detach", "../loose")
    trees["loose"] = os.path.realpath(r.folder + "/../loose")
    def commit(name):
        with open(trees[name] + "/more.txt", "w") as f:
            f.write(name)
        r.git("add", "-A", cwd=trees[name])
        r.git("commit", "-q", "-m", name, cwd=trees[name])
    with open(trees["dirty"] + "/new.txt", "w") as f:
        f.write("新的文件也算\n")
    for name in ("ahead", "pushed", "loose"):
        commit(name)
    # 只存在于可以删除的几个里面的提交，也算会丢失；在远程仓库里的不算
    r.git("reset", "-q", "--hard", "ahead", cwd=trees["same"])
    r.git("update-ref", "refs/remotes/origin/pushed", "pushed")
    r.git("worktree", "lock", "--reason", "在移动硬盘上", trees["kept"])
    os.rename(trees["gone"], trees["gone"] + ".old")
    with_module(r, trees["inside"])
    sleeper = subprocess.Popen(["sleep", "60"], cwd=trees["busy"] + "/src")
    try:
        now = listed()
        assert set(now) == set(trees), now
        by = {n: t["by"] for n, t in now.items()}
        assert by == {n: "claude" if n == "foo" else "" if n in ("mine", "kept", "loose") else "cerdr" for n in trees}, by
        assert {n: t["submodules"] for n, t in now.items() if t["submodules"]} == {"inside": 1}, now
        lost = {n: (t["changes"], t["commits"]) for n, t in now.items() if t["changes"] or t["commits"]}
        assert lost == {"dirty": (1, 0), "ahead": (0, 1), "same": (0, 1), "loose": (0, 1)}, lost
        assert {n for n, t in now.items() if not t["removable"]} == {"busy", "kept"}
        assert now["busy"]["users"] == [{"name": "sleep", "term": ""}] and now["kept"]["locked"] == "在移动硬盘上" and now["gone"]["gone"]
        assert {n for n, t in now.items() if t["suggested"]} == {"clean", "pushed", "foo", "gone"}, now
        assert now["loose"]["branch"] == "" and now["mine"]["branch"] == "worktree-mine"
        # Claude 锁住的：进程还在时算正在使用；已经结束，或者编号给了别的程序，就可以删除
        for lock, users in ((claude_lock(sleeper.pid), [{"name": "sleep", "term": ""}]), (claude_lock(sleeper.pid, 1), []), (claude_lock(999999999, 1), [])):
            r.git("worktree", "lock", "--reason", lock, trees["foo"])
            foo = listed()["foo"]
            assert foo["users"] == users and foo["removable"] == (not users) and foo["locked"] == "", foo
            r.git("worktree", "unlock", trees["foo"])
    finally:
        sleeper.kill()
        sleeper.wait()


def test_remove(new):
    c, r = new(), new_repo("remove")
    make = lambda branch: c.req("worktree.create", machine=MACHINE, folder=r.folder, branch=branch)["path"]
    remove = lambda *paths, **more: c.req("worktree.remove", machine=MACHINE, worktrees=[{"path": p, "project": r.folder, **more} for p in paths])
    branches = lambda: set(r.git("branch", "--format=%(refname:short)").split("\n"))
    r.git("branch", "old")
    a, old, dirty = make("a"), make("old"), make("dirty")
    # 一起新建的分支已经合并时一起删除；原来就有的分支总是留下
    assert remove(a, old) == {"removed": [a, old], "note": ""}
    assert not os.path.exists(a) and not os.path.exists(old) and branches() == {"main", "old", "dirty"}
    # 有改动时要用户同意
    with open(dirty + "/new.txt", "w") as f:
        f.write("x")
    kept = remove(dirty)
    assert kept["removed"] == [] and "没有删除 dirty：其中有还没有提交的改动" == kept["note"], kept
    assert os.path.exists(dirty + "/new.txt")
    assert remove(dirty, discard=True) == {"removed": [dirty], "note": ""} and branches() == {"main", "old"}
    assert not os.path.exists(os.path.dirname(dirty)), "这个项目的目录空了，应当一起删掉"
    # 两个分支上有同样的、没有合并的提交：可以删掉一个，不能两个都删
    one, two = make("one"), make("two")
    with open(one + "/more.txt", "w") as f:
        f.write("x")
    r.git("add", "-A", cwd=one)
    r.git("commit", "-q", "-m", "more", cwd=one)
    r.git("reset", "-q", "--hard", "one", cwd=two)
    done = remove(one, two)
    assert done["removed"] == [one, two] and done["note"] == "worktree 已删除。分支 two 有 1 个提交还没有合并，所以保留了这个分支", done
    assert branches() == {"main", "old", "two"}
    # 不在分支上的提交，删除以后就找不到了
    r.git("worktree", "add", "-q", "--detach", "../loose", "main")
    loose = os.path.realpath(r.folder + "/../loose")
    r.git("commit", "-q", "--allow-empty", "-m", "loose", cwd=loose)
    assert "不在任何分支上的提交" in remove(loose)["note"] and remove(loose, discard=True)["removed"] == [loose]
    # 子模块里的提交只在这里有
    inside = make("inside")
    with_module(r, inside)
    assert remove(inside)["note"] == "没有删除 inside：其中的子模块有还没有推送的提交" and os.path.exists(inside + "/lib/b.txt")
    r.git("push", "-q", "origin", "HEAD:refs/heads/more", cwd=inside + "/lib")
    assert remove(inside) == {"removed": [inside], "note": ""} and branches() == {"main", "old", "two"}
    # Claude 建的，进程已经不在，仍然锁着
    foo = r.folder + "/.claude/worktrees/foo"
    r.git("worktree", "add", "-q", "-b", "worktree-foo", foo)
    r.git("worktree", "lock", "--reason", claude_lock(999999999, 1), foo)
    assert remove(foo) == {"removed": [foo], "note": ""} and branches() == {"main", "old", "two"}
    # 正在使用的、锁住的、主目录和不认识的都不删除；目录已经不在的只去掉记录
    busy, gone = make("busy"), make("gone")
    os.rename(gone, gone + ".old")
    sleeper = subprocess.Popen(["sleep", "60"], cwd=busy)
    try:
        assert "sleep 还在使用它" in remove(busy)["note"]
    finally:
        sleeper.kill()
        sleeper.wait()
    r.git("worktree", "lock", busy)
    assert "已经锁住" in remove(busy)["note"]
    for bad in (r.folder, "/none"):
        assert remove(bad)["removed"] == [], bad
    assert remove(gone)["removed"] == [gone]
    assert os.path.exists(busy + "/src/a.txt") and os.path.exists(r.folder + "/src/a.txt")


def test_close(new):
    """关闭工作区时一起删除用过的。其中的程序正在结束，不算正在使用"""
    c, r = new(), new_repo("close")
    script = "cd src; trap 'sleep 0.4; exit' HUP; while :; do sleep 0.1; done"
    make = lambda **p: c.req("workspace.create", machine=MACHINE, folder=r.folder, cols=60, rows=10, **p)
    w = make(worktree={"branch": "a"}, argv=["sh", "-c", script])
    a = w["worktrees"][0]["path"]
    ask = lambda w: c.req("workspace.worktrees", workspace=w["workspace"])["worktrees"]
    soon("开始运行", lambda: subprocess.run(["pgrep", "-f", "trap 'sleep 0.4"], capture_output=True).returncode == 0)
    [t] = ask(w)
    assert t["machine"] == MACHINE and t["path"] == a and t["removable"] and t["suggested"] and t["users"] == [], t
    # 别的工作区也在使用时不能删除
    other = c.req("workspace.create", machine=MACHINE, folder=a, argv=["sleep", "60"], cols=60, rows=10)
    in_other = {"name": "sleep", "term": other["panels"][0]["input"]["term"]}
    assert in_other["term"].startswith(MACHINE + "/")
    soon("在使用", lambda: ask(w)[0]["users"] == [in_other])
    assert not ask(w)[0]["removable"]
    c.req("workspace.close", workspace=other["workspace"])
    soon("不再使用", lambda: ask(w)[0]["removable"])
    done = c.req("workspace.close", workspace=w["workspace"], remove=[t])
    assert done["removed"] == [a] and done["note"] == "", done
    assert not os.path.exists(a) and r.git("branch", "--format=%(refname:short)") == "main"
    # 没有用过的，或者已经删除的，都不列出；不选择时留着
    w = make(argv=["sleep", "60"])
    assert ask(w) == []
    c.req("workspace.close", workspace=w["workspace"])
    w = make(worktree={"branch": "b"}, argv=["sleep", "60"])
    b = w["worktrees"][0]["path"]
    c.req("workspace.close", workspace=w["workspace"])
    soon("已经关闭", lambda: all(x["workspace"] != w["workspace"] for x in c.req("workspace.list")["workspaces"]))
    assert os.path.exists(b + "/src/a.txt")
    # 其中不停地有程序启动和结束，仍然认得出是即将关闭的终端里的
    w = make(worktree={"branch": "many"}, argv=["sh", "-c", "for i in 1 2 3 4; do while :; do setsid /bin/true; done & done; wait"])
    for _ in range(30):
        [t] = ask(w)
        assert t["users"] == [], t
    # 认不出在哪个终端里的，很快就结束时不算正在使用
    on = [True]
    def brief():
        while on:
            subprocess.run(["sleep", "0.03"], cwd=t["path"], env=ENV)
    others = threading.Thread(target=brief)
    others.start()
    seen = [ask(w)[0]["users"] for _ in range(5)]
    on.clear()
    others.join()
    assert seen == [[]] * 5, seen
    assert c.req("workspace.close", workspace=w["workspace"], remove=[t]) == {"worktrees": [], "removed": [t["path"]], "note": ""}
    # 与终端分离、没有跟着结束的程序：说明是哪个，不删除
    w = make(worktree={"branch": "c"}, argv=["sh", "-c", "setsid sleep 7.7 & sleep 60"])
    [t] = ask(w)
    assert t["users"] == [], t
    done = c.req("workspace.close", workspace=w["workspace"], remove=[t])
    assert done["removed"] == [] and "没有删除 c：sleep 还在使用它" == done["note"] and os.path.exists(t["path"]), done


main(globals())
