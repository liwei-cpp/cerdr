"""自带的界面文字是否都有译文，见 docs/translation.md。只对照源文件，不运行程序。用法：translation_check.py <源文件的目录> [cerdr-mods 的目录]

写了第二个时只报告那里的 mod。窗口先查自带的译文，因此同样的原文也要与自带的一致。"""
import json, os, re, sys

ROOT = sys.argv[1]
HAN = re.compile(r"[\u3400-\u9fff\u3000-\u303f\uff00-\uffef]")
CODE = (".qml", ".js", ".cpp", ".h", ".html")
SHOWN = ("title", "description", "unbuilt")  # 与 config_reader.cpp 的 translate 相同
problems = []


def files(*places, ends=CODE):
    for place in places:
        for folder, inside, names in os.walk(f"{ROOT}/{place}"):
            inside[:] = [i for i in inside if i != "i18n"]
            yield from (f"{folder}/{n}" for n in sorted(names) if n.endswith(ends))


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def in_code(path):
    """qsTr 和 tr 中的文字，相邻的几段连在一起"""
    text = re.sub(r"(?m)^\s*//.*$", "", read(path))
    literal = r'"(?:[^"\\\n]|\\.)*"'
    for m in re.finditer(rf"\b(?:qsTr|tr)\(\s*((?:{literal}\s*\+?\s*)+)", text):
        yield "".join(json.loads(s) for s in re.findall(literal, m[1]))
    for m in re.finditer(r"\b(?:qsTr|tr)\(\s*[^\"\s)][^)]*\)", text):
        if "const char*" not in m[0]:  # 不是在定义 tr
            problems.append(f"{path}：不能检查，应直接写文字：{m[0]}")


def without_comments(text):
    return re.sub(r'("(?:[^"\\\n]|\\.)*")|//.*', lambda m: m[1] or "", text)


def in_program(path):
    """后台程序和命令行中的文字，写在 say、sayText 和 later 里。别处的中文没有译文，说明漏掉了"""
    text = without_comments(read(path))
    literal = r'"(?:[^"\\\n]|\\.)*"'
    for m in re.finditer(rf"\b(?:say|sayText|later)\(\s*((?:{literal}\s*)+)", text):
        yield "".join(json.loads(s) for s in re.findall(literal, m[1]))
    rest = re.sub(rf"\b(?:say|sayText|later)\(\s*(?:{literal}\s*)+", "", text)
    rest = re.sub(rf"\btext\(own_, {literal}, {literal}\)", "", rest)  # 与窗口共用的译文
    for m in re.finditer(r'"description": ("(?:[^"\\\n]|\\.)*")', rest):  # 部件能写的内容
        yield json.loads(m[1])
    rest = re.sub(r'"description": "(?:[^"\\\n]|\\.)*"', "", rest)
    for m in re.finditer(literal, rest):
        if HAN.search(m[0]):
            problems.append(f"{path}：没有放进 say：{m[0]}")


def in_json(value):
    """名称和说明"""
    if isinstance(value, list):
        for v in value:
            yield from in_json(v)
    elif isinstance(value, dict):
        for k, v in value.items():
            if isinstance(v, str):
                if k in SHOWN and HAN.search(v):
                    yield v
            else:
                yield from in_json(v)


def once(pairs):
    d = {}
    for k, v in pairs:
        if k in d:
            problems.append(f"写了两次：{k}")
        d[k] = v
    return d


def data(path):
    return json.loads(re.sub(r"(?m)^\s*//.*$", "", read(path)), object_pairs_hook=once)


def check(where, wanted):
    path = f"{ROOT}/{where}/en.json"
    have = data(path) if os.path.exists(path) else {}
    for text in dict.fromkeys(wanted):
        if text not in have:
            problems.append(f"{where}/en.json 缺少：{json.dumps(text, ensure_ascii=False)}")
    if where == "i18n" and not have.pop("@name", ""):
        problems.append("i18n/en.json 缺少 @name：这种语言自己的名称，显示在设置中")
    for text, english in have.items():
        if text not in wanted:
            problems.append(f"{where}/en.json 多余：{json.dumps(text, ensure_ascii=False)}")
        if where == "i18n/programs":  # 次序不同时，译文写作 {0}、{1}
            places = re.findall(r"\{(\d?)\}", english)
            same = len(places) == text.count("{}") and (not any(places) or sorted(places) == [str(i) for i in range(len(places))])
        else:
            same = sorted(re.findall(r"%\d", text)) == sorted(re.findall(r"%\d", english))
        if not same:
            problems.append(f"{where}/en.json 填入的内容不一致：{text} → {english}")
        if re.search("[‘’“”]", english):  # 在中文字体里有两格宽，会变成 cerdr’ s
            problems.append(f"{where}/en.json 应使用直引号：{english}")
        if HAN.search(english) or not english.strip(" "):
            problems.append(f"{where}/en.json 不是英文：{text} → {english}")
        # 全部自带的放在一起查找，因此同样的原文要有同样的译文
        if where != "functions/i18n" and seen.setdefault(text, english) != english:
            problems.append(f"同样的原文有不同的译文：{text} → {seen[text]}，{english}")
    return len(have)


seen = {}
count = check("i18n", [t for f in files("src/window", "web") for t in in_code(f)] + list(in_json(data(f"{ROOT}/controls.json"))))


def mods():
    return sum(check(f"mods/{mod}/i18n", [t for f in files(f"mods/{mod}") if "/monaco/" not in f for t in in_code(f)]
                     + [t for f in files(f"mods/{mod}", ends=".json") if "/monaco/" not in f for t in in_json(data(f))])
               for mod in sorted(os.listdir(f"{ROOT}/mods")))


count += mods()
if len(sys.argv) > 2:
    ROOT, problems = sys.argv[2], []
    print(f"{mods()} 句译文")
    print("\n".join(problems))
    sys.exit(bool(problems))
for folder in ("claude-code", "claude-code-session"):  # 整个插件有英文的一份，只有文字不同
    for part in (".claude-plugin/plugin.json", "hooks/hooks.json"):
        one, other = read(f"{ROOT}/integrations/{folder}/{part}"), read(f"{ROOT}/integrations/en/{folder}/{part}")
        strip = lambda text: re.sub(r'"(description|statusMessage)": "[^"]*"', r'"\1"', text)
        if strip(one) != strip(other) or HAN.search(other):
            problems.append(f"integrations/en/{folder}/{part} 应与原文只有文字不同")
for name in ("skill.md", "style.md"):
    if HAN.search(read(f"{ROOT}/guides/en/{name}")):
        problems.append(f"guides/en/{name} 中有中文")


def outline(path):
    """一份说明的每一段：是标题、表格还是列表，其中代码的名称和链接到哪里。文字和例子不比较"""
    for part in re.split(r"\n(?=```)|\n", re.sub(r"(?s)\n```(\w+)\n.*?\n```", r"\n```\1", read(path))):
        plain = re.sub(r"i18n/\w+\.json", "i18n/", re.sub(r"<[^<>`]*>", "<>", part))  # 例子中的语言和名称可以不同
        names = {n for n in re.findall(r"`([^`\s({:]*)[^`]*`", plain) if not HAN.search(n)}
        links = {to if to.startswith("http") else os.path.normpath(f"{os.path.dirname(path)}/{to}") for to in re.findall(r"\]\(([^)#]+)\)", part)}
        kind = re.match(r"#+ |\||- |\d\. |```\w*|", part)[0]
        if part and "writing-mods.md" not in str(links):  # 第一行互相链接
            yield part, (kind, names, links)


zh, en = (list(outline(f"{ROOT}/docs/{p}writing-mods.md")) for p in ("", "en/"))
for (text, one), (english, other) in zip(zh, en):
    if one != other:
        problems.append(f"docs/en/writing-mods.md 与原文不一致：\n  {text[:150]}\n  {english[:150]}\n  {one[1] ^ other[1] or ''} {one[2] ^ other[2] or ''}")
        if one[0] != other[0]:
            break  # 多了或者少了一段，后面的都对不上
for path in {p for _, (_, _, links) in zh + en for p in links}:
    if not path.startswith("http") and not os.path.exists(path):
        problems.append(f"writing-mods.md 中的链接不存在：{path}")
if len(zh) != len(en):
    problems.append(f"writing-mods.md 有 {len(zh)} 段，英文的有 {len(en)} 段")
if HAN.search(re.sub(r"(?m)^\[中文\].*$|^\{.*\}$|[（）]", "", read(f"{ROOT}/docs/en/writing-mods.md"))):
    problems.append("docs/en/writing-mods.md 中有中文")
seen = {}
count += check("i18n/programs", [t for f in files("src/server", "src/cli", "src/common") for t in in_program(f) if HAN.search(t)])
seen = {}  # 示例由用户自己安装，不与自带的比较
for mod in sorted(os.listdir(f"{ROOT}/examples/mods")):
    if os.path.exists(f"{ROOT}/examples/mods/{mod}/i18n"):
        count += check(f"examples/mods/{mod}/i18n", [t for f in files(f"examples/mods/{mod}") for t in in_code(f)] + list(in_json(data(f"{ROOT}/examples/mods/{mod}/mod.json"))))
seen = {}
for place in ("functions", "layouts"):
    count += check(f"{place}/i18n", [t for f in files(place, ends=".json") for t in in_json(data(f))])
print(f"{count} 句译文")
print("\n".join(problems))
sys.exit(bool(problems))
