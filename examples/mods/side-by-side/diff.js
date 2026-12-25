.pragma library

// 还没有加入 git 的文件也要列出，因此在索引的副本中登记它们，不改动仓库自己的索引
const script = `
cd "$(git rev-parse --show-toplevel)" || exit 10
if [ "$1" = HEAD ] && ! git rev-parse -q --verify HEAD > /dev/null
then set -- "$(git hash-object -t tree /dev/null)"
fi
dir=$(mktemp -d) || exit 12
trap 'rm -rf "$dir"' EXIT
cp "$(git rev-parse --git-path index)" "$dir/index" 2> /dev/null
export GIT_INDEX_FILE="$dir/index"
git add -N . 2> /dev/null
git -c core.quotePath=false diff --no-color --no-ext-diff --no-textconv --no-relative -M "$1" --
`

// 从上到下的各行。文件名和分段是 { title, file }；其余是 { before, after }，两边各有 line 和 text，没有时为空
function parse(out) {
    const rows = []
    let removed = [], added = [], before = 0, after = 0, inside = false
    // 一段中先删除后增加的行，逐行并排
    const flush = () => {
        for (let i = 0; i < Math.max(removed.length, added.length); ++i)
            rows.push({ before: removed[i] || null, after: added[i] || null, changed: true })
        removed = []
        added = []
    }
    for (const line of out.split("\n")) {
        const hunk = /^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@ ?(.*)/.exec(line)
        if (line.startsWith("diff --git ")) {
            flush()
            inside = false
            rows.push({ title: line.replace(/^diff --git .* b\//, ""), file: true })
        } else if (hunk) {
            flush()
            inside = true
            before = Number(hunk[1])
            after = Number(hunk[2])
            rows.push({ title: hunk[3], file: false })
        } else if (!inside) {
            if (line.startsWith("Binary files ")) rows.push({ title: "二进制文件，不显示内容", file: false })
        } else if (line[0] === "-") {
            removed.push({ line: before++, text: line.slice(1, 1000) })
        } else if (line[0] === "+") {
            added.push({ line: after++, text: line.slice(1, 1000) })
        } else if (line[0] === " ") {
            flush()
            const text = line.slice(1, 1000)
            rows.push({ before: { line: before++, text: text }, after: { line: after++, text: text }, changed: false })
        }
    }
    flush()
    return rows
}
