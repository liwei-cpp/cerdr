.pragma library
// 列出一个项目中的文件，按名称查找。

// 依次输出：项目的根目录，有改动的文件（只有 git 仓库中有），一个空的，全部文件。
// 不在 git 仓库中时列出目录里的文件，不包括隐藏的。目录可能很大，因此最多找 5 秒，没有找完时以 12 结束
const script = `
if root=$(git rev-parse --show-toplevel 2> /dev/null) && [ -n "$root" ]
then
    cd "$root" && echo "$root" || exit
    git --no-optional-locks status --porcelain -z -uall --no-renames && printf '\\0' && git ls-files -z
    exit
fi
pwd
printf '\\0'
find . -name '.?*' -prune -o -name node_modules -prune -o -type f -print0 2> /dev/null &
finding=$!
(sleep 5; kill $finding) > /dev/null 2>&1 &
wait $finding
code=$?
kill $! 2> /dev/null
[ $code -lt 128 ] || exit 12
`

function command(folder) { return { argv: ["sh", "-c", script], cwd: folder } }

// 返回 { root, files }。每个文件有 path（相对于 root）、change（"changed" 有改动、"new" 新的或者为空），
// 以及查找时使用的 low（小写的路径）和 name（文件名从哪里开始）。有改动的排在前面
function parse(out) {
    const start = out.indexOf("\n") + 1, parts = out.slice(start).split("\0")
    parts.pop()  // 最后一个之后是空的，或者没有完整地读到
    const middle = parts.includes("") ? parts.indexOf("") : parts.length
    const files = [], listed = Object.create(null)  // 不用 Set：QML 中的 Set 逐个比较，几万个文件要一分钟
    let last = ""
    const add = (path, change) => {
        if (path === "" || path.endsWith("/")) return  // 里面的另一个仓库以 / 结尾
        files.push({ path, change, low: path.toLowerCase(), name: path.lastIndexOf("/") + 1 })
    }
    for (const entry of parts.slice(0, middle)) {
        const state = entry.slice(0, 2), path = entry.slice(3)
        const deleted = state === "D " || state[1] === "D" && state[0] !== "U"
        if (!deleted) add(path, state === "??" || state[0] === "A" ? "new" : "changed")
        listed[path] = true
    }
    for (const path of parts.slice(middle + 1)) {
        if (path !== last && !listed[path]) add(path.startsWith("./") ? path.slice(2) : path, "")
        last = path  // 合并时有冲突的文件连续出现几次
    }
    return { root: out.slice(0, start - 1), files }
}

// 以 $1 开头的文件和目录，目录以 / 结尾，最多 100 个。~/ 是运行命令的机器上的用户目录
const nearScript = `
case $1 in "~/"*) at=$HOME/\${1#??} ;; *) at=$1 ;; esac
n=0
for f in "$at"*
do
    if [ -d "$f" ]; then printf '%s/\\0' "$f"; elif [ -f "$f" ]; then printf '%s\\0' "$f"; else continue; fi
    n=$((n + 1)); [ $n -lt 100 ] || break
done
`
function near(path) { return { argv: ["sh", "-c", nearScript, "sh", path], timeout: 5000 } }
// 格式与 parse 中的每个文件相同，path 是绝对路径。完全相同的排在前面，它总是最短的
function parseNear(out) {
    return out.split("\0").slice(0, -1).map(path => ({ path, change: "", name: path.lastIndexOf("/", path.length - 2) + 1 }))
        .sort((a, b) => a.path.length - b.path.length || (a.path < b.path ? -1 : 1))
}

// 输入的内容：用空格分开的几部分都要符合。末尾可以写行号，例如 main.cpp:20。path：写的是完整的路径，否则为空
function read(text) {
    const m = /^(.*?)(?::(\d*)(?::\d*)?)?$/.exec(text.trim())
    return { words: m[1].toLowerCase().split(/\s+/).filter(w => w !== ""), line: Number(m[2] || 0),
             path: /^~?\//.test(m[1]) ? m[1] : "" }
}

// 与 word 有多符合，越大越好，不符合时为 -1。连在一起的比分散的好，在文件名中的比在目录中的好
function score(file, word) {
    const low = file.low, name = file.name, at = low.indexOf(word, name)
    if (at === name) return low.length === at + word.length || low[at + word.length] === "." ? 700 : 600
    if (at > 0) return startsWord(file.path, at) ? 500 : 400
    const inPath = low.lastIndexOf(word)
    if (inPath >= 0) return inPath === 0 || low[inPath - 1] === "/" ? 350 : 300
    // 各个字母依次出现。从后面找起，因此尽量在文件名中；分成的段越少越好
    let i = low.length, pieces = 0
    for (let k = word.length - 1; k >= 0; --k) {
        const next = i > 0 ? low.lastIndexOf(word[k], i - 1) : -1
        if (next < 0) return -1
        if (next !== i - 1) ++pieces
        i = next
    }
    return pieces > 5 ? -1 : (i >= name ? 200 : 100) - pieces * 10
}
// 一个单词的开头，例如 worktreeList 中的 L，或者 git_place 中的 p
function startsWord(path, at) {
    const before = path[at - 1], c = path[at]
    return !/[\p{L}\p{N}]/u.test(before) || /\p{Lu}/u.test(c) && !/\p{Lu}/u.test(before)
}

// 符合的文件，最符合的在前，最多 most 个。一样符合时，有改动的、路径短的在前
function search(files, words, most) {
    if (words.length === 0) return { found: files.slice(0, most), count: files.length }
    const groups = {}  // 总分 → 文件。只给要显示的几组排序，文件很多时快得多
    let count = 0
    for (const file of files) {
        let total = 0
        for (const word of words) {
            const n = score(file, word)
            total = n < 0 ? -1 : total + n
            if (n < 0) break
        }
        if (total < 0) continue
        ++count
        if (groups[total]) groups[total].push(file)
        else groups[total] = [file]
    }
    const found = []
    for (const total of Object.keys(groups).map(Number).sort((a, b) => b - a)) {
        if (found.length >= most) break
        found.push(...groups[total].sort((a, b) => (b.change !== "") - (a.change !== "") || a.path.length - b.path.length
                                                   || (a.path < b.path ? -1 : 1)).slice(0, most))
    }
    return { found: found.slice(0, most), count }
}
