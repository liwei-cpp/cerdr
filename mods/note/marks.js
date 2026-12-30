.pragma library
// 编辑时的几个按钮。start 和 end 是选中的范围，没有选中时相同。都返回把 from 到 to 换成 put，
// 以后选中 select 中的范围（相对于 from）；没有要改的时为空

const kStart = /^(\s*)(?:[-*+] \[[ xX]\] |[-*+] |\d+[.)] |#{1,6} )?/  // 一行开头的标记

function isTask(line) { return /^\s*[-*+] \[[ xX]\] /.test(line) }
function isList(line) { return /^\s*[-*+] /.test(line) && !isTask(line) }
function isHeading(line) { return /^#{1,6} /.test(line) }

// 在选中的文字两边加上 mark，已经有的去掉
function around(text, start, end, mark) {
    while (start < end && /\s/.test(text[start])) ++start  // 空白在里面时不起作用
    while (end > start && /\s/.test(text[end - 1])) --end
    const inside = text.slice(start, end), n = mark.length
    if (text.slice(start - n, start) === mark && text.slice(end, end + n) === mark)
        return { from: start - n, to: end + n, put: inside, select: [0, inside.length] }
    if (inside.length > 2 * n && inside.startsWith(mark) && inside.endsWith(mark))
        return { from: start, to: end, put: inside.slice(n, -n), select: [0, inside.length - 2 * n] }
    return { from: start, to: end, put: mark + inside + mark, select: [n, n + inside.length] }
}

// 代码。选中了几行时写成代码块
function code(text, start, end) {
    if (!text.slice(start, end).includes("\n")) return around(text, start, end, "`")
    const [from, to] = lines(text, start, end), inside = text.slice(from, to)
    return { from, to, put: "```\n" + inside + "\n```", select: [3, 3] }  // 光标在写语言的地方
}

// 选中的是网址时把它写进去，光标停在还没有写的那一处
function link(text, start, end) {
    const inside = text.slice(start, end), url = /^\s*(https?:\/\/|www\.)\S+\s*$/i.test(inside)
    const put = url ? "[](" + inside.trim() + ")" : "[" + inside + "]()"
    const at = url || inside === "" ? 1 : put.length - 1
    return { from: start, to: end, put, select: [at, at] }
}

// 在选中的每一行前面加上标记，都已经有时去掉。原来是别的标记时换掉
function prefix(text, start, end, mark, has) {
    const [from, to] = lines(text, start, end), old = text.slice(from, to).split("\n")
    const several = old.length > 1, on = old.every(l => has(l) || several && l.trim() === "") && old.some(has)
    const now = old.map(l => several && l.trim() === "" ? l
        : l.replace(kStart, (all, space) => (mark === "## " ? "" : space) + (on ? "" : mark)))
    const put = now.join("\n"), caret = Math.max(0, start - from + now[0].length - old[0].length)
    return { from, to, put, select: start === end ? [caret, caret] : [0, put.length] }
}

// 选中的各行的整个范围。只选到下一行开头时不算那一行
function lines(text, start, end) {
    if (end > start && text[end - 1] === "\n") --end
    const next = text.indexOf("\n", end)
    return [text.lastIndexOf("\n", start - 1) + 1, next < 0 ? text.length : next]
}
