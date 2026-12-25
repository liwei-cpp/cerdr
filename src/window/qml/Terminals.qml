import QtQuick
import Cerdr.Window

// 所有终端及其中 agent 的状态。界面只通过它了解和操作终端；
// agent 列表以后改为可替换的 mod 时，使用的也是这些内容。
QtObject {
    id: store

    required property ServerLink link
    property var newSize: () => ({})  // 新终端的尺寸

    property bool ready: false  // 已经得到终端列表
    property string current: ""
    property var infos: ({})                       // 地址 → 终端信息
    readonly property ListModel list: ListModel {}  // 只含 term，按新建的顺序
    // 需要用户处理的，最紧急、等得最久的在前
    readonly property var waiting: {
        const all = terms().filter(t => urgency(infos[t]) > 0)
        return all.sort((a, b) => urgency(infos[b]) - urgency(infos[a]) || since(infos[a]) - since(infos[b]))
    }
    // 显示的顺序：需要处理的在前，其余保持新建的顺序，避免列表频繁变动
    readonly property var order: waiting.concat(terms().filter(t => !waiting.includes(t)))

    signal loaded()
    signal failed(string message)

    function terms() { return Object.keys(infos) }
    function name(info) {
        const s = info.name || info.title || info.command || qsTr("终端")
        return s.length > 60 ? s.slice(0, 60) + "…" : s
    }
    function since(info) { return info.status ? info.status.since : info.notice ? info.notice.since : 0 }
    function urgency(info) {
        const s = info.status ? info.status.state : ""
        return s === "blocked" ? 4 : s === "error" ? 3 : s === "done" ? 2 : info.notice ? 1 : 0
    }

    function select(term) { if (infos[term]) current = term }
    function selectNext(step) {
        const i = order.indexOf(current)
        if (order.length > 0) current = order[(i + step + order.length) % order.length]
    }
    function selectWaiting() {
        const next = waiting[(waiting.indexOf(current) + 1) % waiting.length]
        if (next) current = next
    }

    // what：command（为空时打开 shell）、cwd、name
    function create(what, done) {
        link.request("term.create", Object.assign({}, newSize(), what), (ok, error) => {
            if (!error) {
                put(ok)
                current = ok.term
            }
            if (done) done(error)
            else if (error) failed(error)
        })
    }
    function close(term) { link.request("term.close", { term: term }, report) }
    function rename(term, name) { link.request("term.rename", { term: term, name: name }, report) }
    function restart(term) {
        const old = infos[term]
        create({ command: old.command, cwd: old.cwd, name: old.name }, error => error ? failed(error) : close(term))
    }
    function report(ok, error) { if (error) failed(error) }

    function put(info) {
        const now = Date.now()
        for (const k of ["status", "notice"])
            if (info[k]) info[k].since = now - info[k].age
        const isNew = !infos[info.term]
        infos = Object.assign({}, infos, { [info.term]: info })
        if (isNew) list.append({ term: info.term })
    }
    function drop(term) {
        if (!infos[term]) return
        const i = order.indexOf(term)
        const neighbour = order[i + 1] || order[i - 1] || ""
        const rest = Object.assign({}, infos)
        delete rest[term]
        if (current === term) current = neighbour
        infos = rest
        for (let n = 0; n < list.count; ++n)
            if (list.get(n).term === term) return list.remove(n)
    }
    function load() {
        link.request("term.list", {}, (ok, error) => {
            if (error) return failed(error)
            const now = ok.terms.map(t => t.term)
            for (const t of terms()) if (!now.includes(t)) drop(t)
            ok.terms.forEach(put)
            if (!infos[current]) current = infos[ok.current] ? ok.current : now[now.length - 1] || ""
            loaded()
            ready = true
        })
    }

    readonly property Connections events: Connections {
        target: store.link
        function onReadyChanged() {
            if (store.link.ready) store.load()
            else store.ready = false
        }
        function onEvent(m) {
            if (m.t === "term.info") store.put(m)
            else if (m.t === "term.exit" && !m.kept) store.drop(m.term)
            else if (m.t === "machine.offline")
                store.terms().filter(t => t.startsWith(m.machine + "/")).forEach(store.drop)
        }
    }
}
