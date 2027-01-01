"""接口有没有变化，见 docs/mod-design.md“接口的版本”。用法：interface_check.py <源码目录> <构建目录> [--write]

别人写的 mod 和 layout 依靠这些：模块 Cerdr 中写进 docs/writing-mods.md 的类型和成员，能写的字段，部件的样子，
自带的功能，能用的 Qt 模块，以及网页中显示 Markdown 的部分。
与 tests/interface.txt 比较，它是上一次发布时的。增加了内容，小号要加一；去掉或者改变了已有的，大号要加一。
版本在 src/server/interface_version.h。发布时用 --write 更新 interface.txt。
没有类型的内容（例如 Cerdr.mods 的每一项里有什么）查不出来，修改时自己留意。
"""
import glob, json, os, re, sys


def braces(text):
    """C++ 的初始化列表 → 嵌套的列表，只留下字符串"""
    stack = [[]]
    for token in re.finditer(r'"((?:[^"\\]|\\.)*)"|//[^\n]*|([{}])', text):
        if token[2] == "{":
            stack.append([])
        elif token[2] == "}":
            done = stack.pop()
            stack[-1].append(done)
        elif token[1] is not None:
            stack[-1].append(token[1])
    return stack[0]


def types(text):
    """生成的 .qmltypes：C++ 写的类型 → 其中的成员，包括继承来的"""
    found, stack = {}, []
    for token in re.finditer(r'(\w+) \{|(\})|(\w+): (?:"([^"]*)"|\["\w+/(\w+) |[^\n;}]*)', text):
        if token[1]:
            stack.append({"kind": token[1], "inside": []})
        elif token[2]:
            done = stack.pop()
            if stack:
                stack[-1]["inside"].append(done)
            if done["kind"] == "Component":
                found[done["name"]] = done
        elif stack:
            stack[-1].setdefault(token[3], token[5] or token[4])
    shown = lambda name: re.sub(r"(\w+)\*?", lambda m: found.get(m[1], {}).get("exports") or m[0], name or "?")

    def members(one):
        base = members(found[one["prototype"]]) if one.get("prototype") in found else set()
        for m in one["inside"]:
            if m["kind"] == "Property":
                base.add(f"{m['name']} {shown(m['type'])}")
            elif m["kind"] in ("Method", "Signal"):
                base.add(f"{m['name']}({', '.join(shown(p.get('type')) for p in m['inside'] if p['kind'] == 'Parameter')})")
        return base

    return {one["exports"]: members(one) for one in found.values() if one.get("exports")}


def components(folder):
    """用 QML 写的控件。JS 函数增加参数不影响原来的调用，因此只看名称"""
    found = {}
    for path in glob.glob(folder + "/*.qml"):
        text = open(path, encoding="utf-8").read()
        found[os.path.basename(path)[:-4]] = {f"{m[2]} {m[1]}" for m in re.finditer(r"^    (?:(?:readonly|required|default) )*property (\S+) (\w+)", text, re.M)} \
            | {m[1] + "()" for m in re.finditer(r"^    (?:signal|function) (\w+)\(", text, re.M)}
    return found


def qt_modules(source):
    return [line for line in open(source + "/scripts/qt-modules.txt", encoding="utf-8").read().split("\n") if line and line[0] != "#"]


def current(source, build):
    read = lambda path: open(os.path.join(source, path), encoding="utf-8").read()
    written = set(re.findall(r"\w+", " ".join(re.findall(r"```.*?```|`[^`\n]+`", read("docs/writing-mods.md"), re.S))))
    lines = set()
    made = types(open(build + "/qml/Cerdr/cerdr_api.qmltypes", encoding="utf-8").read())
    for name, members in [*made.items(), *components(source + "/src/window/api").items()]:
        if name in written:
            lines.add(f"类型 {name}")
            lines |= {f"类型 {name}.{m}" for m in members if re.match(r"\w+", m)[0] in written}
    fields = read("src/server/config_fields.cpp")
    [tables] = braces(fields[fields.index("kTables = {") + 10:fields.index("};\n    return kTables")] + "}")
    for name, all_ in tables:
        lines |= {f"字段 {name}.{f[0]} {kind}" for f in all_ for kind in f[1].split("|")}
    parts = json.loads("{" + re.search(r'kFields = Json::parse\(R"\(\{(.*?)\}\)"', read("src/server/style_files.cpp"), re.S)[1] + "}")
    lines |= {f"样子 {name} {f['type']}{' 能随状态变化' if f.get('state') else ''}" for name, f in parts.items()}
    lines |= {f"公用控件 {name}" for name in json.loads(read("controls.json"))["parts"]}
    lines |= {f"Qt 模块 {name}" for name in qt_modules(source)}
    view = read("web/markdown.js")
    for name in re.findall(r"^    (\w+)\(", view[:view.index("\n}\n")], re.M):  # 类 MarkdownView 在最前面
        if f"`{name}(" in read("docs/writing-mods.md") or name == "constructor":
            lines.add(f"网页 MarkdownView.{name}()")
    for path in glob.glob(source + "/functions/*.json"):
        f = json.loads(open(path, encoding="utf-8").read())
        lines.add(f"功能 {f['id']}")
        lines |= {f"功能 {f['id']} 输入 {n} {v['type']} {'必须写' if v.get('required') else '可以不写'}" for n, v in f["input"].items()}
        lines |= {f"功能 {f['id']} 结果 {n} {v['type']}" for n, v in f.get("output", {}).items()}
    return lines


def judge(version, before, was, now):
    """版本 version 的接口是 now，上一次发布的 before 是 was。返回有什么不对"""
    if version < before:
        return [f"接口的版本 {version} 比发布过的 {before} 还小"]
    # 已有的功能多了一项必须写的，原来的调用就不能用了
    must = {l for l in now - was if l.endswith(" 必须写") and " ".join(l.split()[:2]) in was}
    wrong = []
    if broken := sorted(was - now | must):
        if version[0] == before[0]:
            wrong += ["别人写的 mod 或 layout 会因此不能用。保留原来的写法，或者把大号加一："] + broken
    elif added := sorted(now - was):
        if version == before:
            wrong += ["增加了内容，小号应加一："] + added
    return wrong


def main(source, build, write):
    header = open(source + "/src/server/interface_version.h", encoding="utf-8").read()
    version = tuple(map(int, re.search(r"kInterface\{(\d+), (\d+)\}", header).groups()))
    name, now, record = "%d.%d" % version, current(source, build), source + "/tests/interface.txt"
    if write:
        with open(record, "w", encoding="utf-8") as f:
            f.write("\n".join([f"接口 {name}", *sorted(now)]) + "\n")
        return print(f"写好了：接口 {name}，{len(now)} 项")
    first, *was = open(record, encoding="utf-8").read().splitlines()
    wrong = judge(version, tuple(map(int, first.split()[1].split("."))), set(was), now)
    for path in ("docs/writing-mods.md", "docs/en/writing-mods.md"):
        text = open(f"{source}/{path}", encoding="utf-8").read()
        if f'"cerdr": "{name}"' not in text:
            wrong.append(f"{path} 中没有写明现在的版本 {name}")
        if missing := [m for m in qt_modules(source) if f"`{m}`" not in text]:
            wrong.append(f"{path} 中没有写明能用的 Qt 模块 {missing}")
    for path in glob.glob(source + "/examples/mods/*/mod.json") + glob.glob(source + "/examples/layouts/*/layout.json"):
        found = re.search(r'"cerdr": "(\d+)\.(\d+)"', open(path, encoding="utf-8").read())
        if not found or int(found[1]) != version[0] or int(found[2]) > version[1]:
            wrong.append(f"{os.path.relpath(path, source)} 中没有写明能用的版本")
    print("\n".join(wrong) or f"接口 {name}，{len(now)} 项，没有问题")
    sys.exit(bool(wrong))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], "--write" in sys.argv)
