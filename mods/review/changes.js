.pragma library
// 读取 git 仓库中的改动。

// 依次输出：仓库的根目录，各个文件的统计，改动的内容。
// 还没有加入 git 的文件也要列出，因此在索引的副本中登记它们，不改动仓库自己的索引
const script = `
root=$(git rev-parse --show-toplevel) && cd "$root" || exit 10
if [ "$1" = HEAD ] && ! git rev-parse -q --verify HEAD > /dev/null
then base=$(git hash-object -t tree /dev/null)
else base=$(git rev-parse -q --verify "$1^{commit}") || exit 11
fi
dir=$(mktemp -d) || exit 12
trap 'rm -rf "$dir"' EXIT
cp "$(git rev-parse --git-path index)" "$dir/index" 2> /dev/null
export GIT_INDEX_FILE="$dir/index"
git add -N . 2> /dev/null
changes() { git diff --no-color --no-ext-diff --no-textconv --no-relative --submodule=short -M "$@" "$base" --; }
echo "$root"
changes --numstat -z && printf '\\0\\0' && changes
`

const longest = 2000  // 一行最多显示的字数，压缩过的代码可能一行就有几兆

function command(repo, base) {
    return { argv: ["sh", "-c", script, "sh", base], cwd: repo, timeout: 60000 }
}

// 返回 { root, files, rows, last }，root 是仓库的根目录，last 是最大的行号。
// files 的 gone 表示不能打开：已经删除，或者是一个子模块。
// rows 是从上到下的各行，kind 为 file、hunk、line 或 note。line 的 at 是打开文件时转到哪一行
function parse(out) {
    const start = out.indexOf("\n") + 1, end = out.indexOf("\0\0", start)
    const files = [], rows = [], root = out.slice(0, start - 1)
    if (end < 0) return { root: root, files: files, rows: rows, last: 0 }
    const names = out.slice(start, end).split("\0")
    for (let i = 0; i < names.length; ++i) {
        const parts = names[i].split("\t")
        if (parts.length < 3) continue
        const f = { path: parts.slice(2).join("\t"), from: "", added: parseInt(parts[0]) || 0, removed: parseInt(parts[1]) || 0, row: -1, gone: false }
        if (f.path === "") {  // 改名的写作：空，原来的名字，新的名字
            f.from = names[++i]
            f.path = names[++i]
        }
        files.push(f)
    }
    let at = end, file = null, index = -1, before = 0, after = 0, last = 0, inside = false
    while (out.charCodeAt(at) === 0) ++at
    for (const full of out.slice(at).split("\n")) {
        if (full.startsWith("diff --git ")) {
            file = files[++index]
            if (!file) break
            file.row = rows.length
            inside = false
            rows.push({ kind: "file", file: file.path, from: file.from, added: file.added, removed: file.removed })
            continue
        }
        if (!file) continue
        const hunk = full.startsWith("@@ ") && /^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@ ?(.*)/.exec(full)
        if (hunk) {
            inside = true
            before = Number(hunk[1])
            after = Number(hunk[2])
            if (hunk[3] || after > 1) rows.push({ kind: "hunk", text: hunk[3] })
            continue
        }
        if (!inside) {
            if (full.startsWith("deleted file ") || /^(index|new file mode) .*\b160000$/.test(full)) file.gone = true
            if (full.startsWith("Binary files ")) rows.push({ kind: "note", text: qsTr("二进制文件，不显示内容") })
            continue
        }
        const sign = full[0]
        if (sign === "\\") rows.push({ kind: "note", text: qsTr("文件末尾没有换行") })
        if (sign !== " " && sign !== "+" && sign !== "-") continue
        const text = full.slice(1, longest + 1).replace(/\r$/, "") + (full.length > longest + 1 ? "…" : "")
        rows.push({ kind: "line", file: file.path, sign: sign, text: text, side: sign === "-" ? "old" : "new",
                    old: sign === "+" ? 0 : before, now: sign === "-" ? 0 : after, line: sign === "-" ? before : after, at: after })
        if (sign !== "+") ++before
        if (sign !== "-") ++after
        last = Math.max(last, before, after)
    }
    return { root: root, files: files, rows: rows, last: last }
}

// 打开一个文件时转到哪一行：第一处改动
function firstChange(rows, file) {
    const row = rows.find(r => r.kind === "line" && r.file === file && r.sign !== " ")
    return row ? row.at : 0
}

// 一个文件准备怎样修改，hunks 是 Cerdr.compare 的结果。返回的内容与 parse 相同
function single(name, hunks) {
    const lines = hunks.split("\n"), count = sign => lines.filter(l => l[0] === sign).length
    return parse(`\n${count("+")}\t${count("-")}\t${name}\0\0\0diff --git \n${hunks}`)
}

function keyOf(x) { return x.side + x.line + ":" + x.file }

// 代码又有变化时，让意见跟着原来的那一行移动。找不到的标为 lost，仍然保留
function relocate(comments, rows) {
    const lines = rows.filter(r => r.kind === "line")
    return comments.map(c => {
        const same = lines.filter(r => r.file === c.file && r.side === c.side && r.text === c.code)
        same.sort((a, b) => Math.abs(a.line - c.line) - Math.abs(b.line - c.line))
        return Object.assign({}, c, { lost: same.length === 0, line: same.length ? same[0].line : c.line })
    })
}

function asText(comments, summary) {
    // 一次填入全部内容：代码和意见里可能也有 %1 这样的文字
    const fill = (text, ...values) => text.replace(/%(\d)/g, (all, n) => values[n - 1] ?? all)
    const list = comments.map(c => fill(c.side === "old" ? qsTr("- %1 第 %2 行（已删除） `%3`：%4") : qsTr("- %1 第 %2 行 `%3`：%4"),
                                        c.file, c.line, c.code.trim(), c.text))
    if (summary) list.push(fill(qsTr("- 总体：%1"), summary))
    return qsTr("审阅意见：") + "\n" + list.join("\n") + "\n"
}
