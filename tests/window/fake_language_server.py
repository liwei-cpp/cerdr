#!/usr/bin/python3 -I
# language_test.cpp 使用的假的语言服务器。
# 每个 bad 是错误，odd 是警告，MODULE 表示项目没有编译过（有了文件 built 以后不算），crash 使它意外结束。收到的方法依次记在 log 中；
# 它知道的内容写进 text，用来检查传过去的修改对不对。要等到 configuration 的应答以后才检查。
# “def 名字”是定义，在项目和它旁边的 outside 目录（项目以外）里找
import json, os, re, sys
from urllib.parse import quote, unquote
here = os.path.dirname(os.path.abspath(sys.argv[0]))
def note(line):
    with open(here + "/log", "a") as f: f.write(line + "\n")
note(f"start {os.getpid()} {os.getcwd()}")
def send(**m):
    b = json.dumps({"jsonrpc": "2.0", **m}).encode()
    sys.stdout.buffer.write(b"Content-Length: %d\r\n\r\n" % len(b) + b); sys.stdout.buffer.flush()
texts, configured, root = {}, False, ""
def units(s): return len(s.encode("utf-16-le")) // 2
def offset(text, at):
    lines = text.split("\n")
    line = lines[at["line"]].encode("utf-16-le")[:2 * at["character"]].decode("utf-16-le")
    return sum(len(l) + 1 for l in lines[:at["line"]]) + len(line)
def span(line, m): return {"start": {"line": line, "character": m.start()}, "end": {"line": line, "character": m.end()}}
def word(uri, at): return next((w for w in re.finditer(r"\w+", texts[uri][0].split("\n")[at["line"]]) if w.start() <= at["character"] <= w.end()), None)
def find(pattern):
    for folder in (root, here + "/outside"):
        for path, _, names in os.walk(folder):
            for name in sorted(names):
                uri = "file://" + quote(path + "/" + name)
                if not name.endswith(".fake") and folder == root: continue
                for y, line in enumerate((texts[uri][0] if uri in texts else open(path + "/" + name).read()).split("\n")):
                    for m in re.finditer(pattern, line): yield uri, y, m
def check(uri):
    text, version = texts[uri]
    with open(here + "/text", "w", newline="") as f: f.write(text)
    if "crash" in text: sys.exit("内存不够了")
    if not configured: return
    found = []
    for y, line in enumerate(text.split("\n")):
        for m in re.finditer("bad|odd|MODULE", line):
            if m[0] == "MODULE" and os.path.exists(here + "/built"): continue
            x = units(line[:m.start()])
            found.append({"range": {"start": {"line": y, "character": x}, "end": {"line": y, "character": x + units(m[0])}},
                          "severity": 1 if m[0] == "bad" else 2,
                          "message": "Failed to import X" if m[0] == "MODULE" else f"第 {y + 1} 行的 {m[0]} 不对"})
    send(method="textDocument/publishDiagnostics", params={"uri": uri, "version": version, "diagnostics": found})
while True:
    n = 0
    while (l := sys.stdin.buffer.readline().strip()):
        if l.lower().startswith(b"content-length:"): n = int(l.split(b":")[1])
    if not n: break
    m = json.loads(sys.stdin.buffer.read(n)); method, p = m.get("method", "应答"), m.get("params") or {}
    uri = (p.get("textDocument") or {}).get("uri", "")
    note(method + (" " + unquote(uri).rsplit("/", 1)[1] if uri else ""))
    if method == "initialize":
        note("root " + str(p["rootUri"] and unquote(p["rootUri"])))
        send(id=m["id"], result={"capabilities": {"textDocumentSync": {"openClose": True, "change": 2}, "hoverProvider": True, "definitionProvider": True, "referencesProvider": True}})
        root = p["rootUri"] and unquote(p["rootUri"])[7:]
    elif method == "initialized": send(id="q", method="workspace/configuration", params={"items": [{"section": "x"}]})
    elif method == "应答" and m["id"] == "q":
        configured = m["result"] == [None]
        for u in texts: check(u)
    elif method == "textDocument/didOpen":
        texts[uri] = p["textDocument"]["text"], p["textDocument"]["version"]; note("language " + p["textDocument"]["languageId"]); check(uri)
    elif method == "textDocument/didChange":
        text = texts[uri][0]
        for c in p["contentChanges"]:
            if "range" not in c: text = c["text"]
            else: text = text[:offset(text, c["range"]["start"])] + c["text"] + text[offset(text, c["range"]["end"]):]
        texts[uri] = text, p["textDocument"]["version"]; check(uri)
    elif method == "textDocument/didClose": del texts[uri]
    elif method == "textDocument/hover":
        w = word(uri, p["position"])
        send(id=m["id"], result={"contents": {"kind": "markdown", "value": f"**说明**：`{w[0]}`"}} if w else None)
    elif method == "textDocument/definition":
        w = word(uri, p["position"])
        send(id=m["id"], result=[{"originSelectionRange": span(p["position"]["line"], w), "targetUri": u, "targetRange": span(y, d),
                                  "targetSelectionRange": {**span(y, d), "start": {"line": y, "character": d.start() + 4}}}
                                 for u, y, d in find(rf"\bdef {w[0]}\b")] if w else None)
    elif method == "textDocument/references":
        w = word(uri, p["position"])
        send(id=m["id"], result=[{"uri": u, "range": span(y, d)} for u, y, d in find(rf"\b{w[0]}\b")] if w else None)
