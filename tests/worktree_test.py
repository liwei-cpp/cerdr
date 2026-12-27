"""git worktree 的测试：新建、复制 git 不管的文件，以及记录每个工作区用过哪些。用法见 protocol_lab.py。"""
import os, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import CLEANUP, MACHINE, Lab, OwnServer, Repo, main, soon


def new_repo(name):
    base = tempfile.mkdtemp(prefix="cerdr-test-")
    CLEANUP.append(base)
    return Repo(f"{base}/{name}")


def inside(path):
    """其中的全部文件，不包括 .git"""
    return {os.path.relpath(f"{d}/{f}", path) for d, _, files in os.walk(path) for f in files if f != ".git"}


def used(c, workspace):
    w = next(w for w in c.req("workspace.list")["workspaces"] if w["workspace"] == workspace)
    return [(os.path.basename(t["path"]), t["by"]) for t in w["worktrees"]]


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
    assert tree == {"machine": MACHINE, "path": tree["path"], "project": r.folder, "by": "cerdr"}, w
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
        assert used(c, w["workspace"]) == [("work-1", "cerdr")], used(c, w["workspace"])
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
            soon("进入过 " + name, lambda: name in [n for n, _ in used(s.c, w)])
        s.type(term, "cd " + r.folder, "app")
        # 子 agent 使用的，终端没有进入。hook 不能输出任何内容
        s.type(term, "claude", "is new")
        for folder in (trees["agent-1"] + "/src", trees["foo"], r.folder, "/"):
            s.type(term, "sub " + folder, f"sub [] {folder}")
        everything = [("foo", "claude"), ("mine", ""), ("agent-1", "claude")]
        assert used(s.c, w) == everything, used(s.c, w)
        assert used(s.c, other) == []
        # 子 agent 没有改动时，它的 worktree 会自动删除。记录新的时去掉已经不在的
        r.git("worktree", "remove", trees["agent-1"])
        r.git("worktree", "add", "-q", "-b", "agent-2", ".claude/worktrees/agent-2")
        s.type(term, "sub " + r.folder + "/.claude/worktrees/agent-2", "agent-2")
        everything = [("foo", "claude"), ("mine", ""), ("agent-2", "claude")]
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
        assert not {"foo", "agent-2"} & {name for name, _ in used(s.c, s.spaces()[0]["workspace"])}


main(globals())
