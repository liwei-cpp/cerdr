import QtQuick
import Cerdr
import Cerdr.Shell

// 安装、更新、退回和卸载 mod 与 layout，设计见 docs/mod-design.md 第 9 节“安装、更新和退回”。
// 安装的是能运行的程序，因此由窗口自己显示，mod 不能代替用户同意。不主动联网，按了才查看。
FocusScope {
    id: root

    // cerdr 提供的仓库，按一下就填好地址并且查看
    readonly property var official: [
        { name: "packagesOurMods", from: "https://github.com/liwei-cpp/cerdr-mods", text: qsTr("cerdr 提供的 mod") },
        { name: "packagesOurLayouts", from: "https://github.com/liwei-cpp/cerdr-layouts", text: qsTr("cerdr 提供的 layout") }
    ]
    property bool shown: false
    property bool adding: false      // 正在看仓库里的，否则是已经安装的
    property var installed: []       // 已经安装的
    property var updates: ({})       // 有更新的，用 key 查找
    property var found: []           // 查看的仓库里有什么
    property var seen: []            // 查看过的，{ from, latest }
    property string looked: ""       // 正在看的仓库的地址
    property string stable: ""       // 它最新的版本标签，没有时为空
    property string branch: ""       // 它默认的分支
    property bool latest: false      // 看分支上最新的，不看稳定版
    property var ticked: ({})        // 选中的，用 key 查找
    property var failed: ({})        // key → 没有成功的原因
    property string removing: ""     // 再按一次就卸载的一项
    property string busy: ""         // 正在做什么，写给用户看
    property string said: ""         // 查看的结果，或者不能查看的原因
    property bool wrong: false       // said 是错误
    property int current: -1         // 用键盘选到的一项
    property var waiting: []         // 刚装好的 layout，等后台发现它们
    property string kind: ""         // 只看 mod 或者 layout，为空时都看
    property bool fresh: false       // 只看没有安装的
    readonly property var all: adding ? found : installed
    // 两种都有时才可以选，否则不起作用
    readonly property bool bothKinds: all.some(p => p.kind === "mod") && all.some(p => p.kind !== "mod")
    readonly property bool someFresh: adding && all.some(p => p.state === "new") && all.some(p => p.state !== "new")
    readonly property var rows: all.filter(p => (!bothKinds || !kind || p.kind === kind) && (!someFresh || !fresh || p.state === "new"))
    readonly property bool several: all.filter(p => offered(p)).length > 1  // 有几个可以选，才需要全选
    // 选中和安装都只管看得见的，不会装上用户没有看到的
    readonly property var able: rows.filter(p => offered(p))
    readonly property var chosen: able.filter(p => ticked[key(p)]).map(p => adding ? p : updates[key(p)])
    signal finished(string message)    // 对话框关上以后才做完
    signal incomplete(string layout)   // 刚装好的 layout 缺少 mod

    function key(p) { return p.kind + "/" + p.id }
    function source(p) { return p.from.split("#")[0] }  // 它的仓库
    function follows(p) { return { from: source(p), latest: !p.version } }  // 更新时看哪里
    function same(a, b) { return a.from === b.from && !!a.latest === !!b.latest }
    // mod 在前面，layout 在后面，其余保持原来的次序
    function sorted(all) { return all.filter(p => p.kind === "mod").concat(all.filter(p => p.kind !== "mod")) }
    function open() {
        if (shown) return
        shown = true
        failed = {}
        address.text = address.text || official[0].from
        show(false)
        reload(() => { if (installed.length === 0) show(true) })  // 这时用户可能已经自己换过，不能换回来
    }
    function close() {
        shown = false
        removing = ""
    }
    function show(repository) {
        adding = repository
        current = -1
        removing = said = ""
        takeFocus()
    }
    function takeFocus() {
        if (adding && current < 0) address.forceActiveFocus()
        else keys.forceActiveFocus()
    }

    // 重新读取已经安装的
    function reload(then) {
        Shell.packages("list", {}, (ok, error) => {
            if (error) fail(error)
            else renew(() => installed = sorted(ok.packages))
            if (then) then()
        })
    }
    function fail(message) {
        said = message
        wrong = true
    }
    // 查看 from 中的各个仓库，then 得到其中的内容，不能取得的 { from, latest, message }，以及各个仓库的版本
    function look(from, cached, then) {
        Shell.packages("look", { from: from, cached: cached }, (ok, error) => {
            busy = ""
            if (error) return fail(error)
            seen = seen.concat(from.filter(f => !seen.some(s => same(s, f))))
            then(ok.found, ok.failed, ok.sources)
        })
    }
    function lookAt(other) {
        const from = address.text.trim()
        if (busy || from === "") return
        if (from !== looked) {
            looked = from
            stable = branch = ""
            latest = false
        } else if (other !== undefined) latest = other
        busy = qsTr("正在查看…")
        said = ""
        wrong = false
        untick(found)  // 上一个仓库里勾的不算
        found = []
        failed = {}
        look([{ from: from, latest: latest }], false, (all, lost, sources) => {
            if (lost.length > 0) fail(lost[0].message)
            for (const s of sources) {
                stable = s.version
                branch = s.branch
            }
            const mods = all.filter(p => p.kind === "mod").length
            found = sorted(all)
            if (all.length > 0) said = qsTr("其中有 %1 个 mod、%2 个 layout，勾选要安装的。").arg(mods).arg(all.length - mods)
        })
    }
    function check() {
        const from = installed.filter(p => p.from).map(follows)
        if (busy || from.length === 0) return
        busy = qsTr("正在检查更新…")
        said = ""
        wrong = false
        failed = {}
        look(from.filter((f, i) => from.findIndex(o => same(o, f)) === i), false, (all, lost) => {
            const more = {}, on = Object.assign({}, ticked)
            for (const p of all.filter(p => p.state === "update")) {
                more[key(p)] = p
                on[key(p)] = !p.problem
            }
            updates = more
            ticked = on
            // 一个来源不能取得，不影响别的，原因写在从那里安装的各项下面
            const problems = {}
            for (const p of installed.filter(p => p.from)) for (const l of lost) if (same(l, follows(p))) problems[key(p)] = l.message
            failed = problems
            const count = Object.keys(more).length, missed = Object.keys(problems).length, some = installed.some(p => p.from && !problems[key(p)])
            said = count > 0 && missed > 0 ? qsTr("%1 个有更新，%2 个没有检查成功。").arg(count).arg(missed)
                 : count > 0 ? qsTr("%1 个有更新。").arg(count)
                 : missed > 0 && some ? qsTr("其余的都是最新的，%1 个没有检查成功。").arg(missed)
                 : missed > 0 ? qsTr("%1 个没有检查成功。").arg(missed) : qsTr("都是最新的。")
        })
    }
    // 安装、退回或者卸载以后，已经查看过的不再联网，只重新比较
    function refresh(then) {
        reload(() => {
            const has = installed.filter(p => p.from).map(follows)
            const from = seen.filter(f => found.some(p => source(p) === f.from.split("#")[0]) || has.some(h => same(h, f)))
            const done = () => { busy = ""; if (then) then() }
            if (from.length === 0) return done()
            Shell.packages("look", { from: from, cached: true }, (ok, error) => {
                const all = {}
                const exactly = p => key(p) + p.from + "@" + (p.version || "")  // 稳定版和最新的可能都看过
                for (const p of error ? [] : ok.found) all[exactly(p)] = p
                renew(() => found = found.map(p => all[exactly(p)] || p))
                const more = {}
                for (const p of Object.values(all)) if (updates[key(p)] && p.state === "update") more[key(p)] = p
                updates = more
                done()
            })
        })
    }
    function install() {
        const what = chosen
        if (busy || what.length === 0) return
        busy = adding ? qsTr("正在安装…") : qsTr("正在更新…")
        failed = {}
        Shell.packages("install", { items: what.map(p => ({ kind: p.kind, id: p.id, from: p.from, commit: p.commit, version: p.version })) }, (ok, error) => {
            const problems = {}, on = Object.assign({}, ticked)
            for (const p of error ? what.map(w => ({ kind: w.kind, id: w.id, message: error })) : ok.failed) problems[key(p)] = p.message
            const done = error ? [] : ok.installed
            for (const p of done) delete on[key(p)]
            failed = problems
            ticked = on
            const reasons = Object.values(problems)
            if (!shown) {
                busy = ""
                return finished(reasons[0] || qsTr("已经安装 %1").arg(done.map(p => p.id).join("、")))
            }
            waiting = done.filter(p => p.kind === "layout").map(p => p.id)
            giveUp.restart()
            refresh(() => {
                if (reasons.length === 0) said = qsTr("装好了 %1 个。").arg(done.length)
                find()
            })
        })
    }
    // 刚装好的 layout 缺少 mod 时，接着询问
    function find() {
        if (!shown || busy) return
        const lacking = Cerdr.layouts.find(l => waiting.includes(l.id) && l.missing.length > 0)
        if (!lacking) return
        waiting = []
        close()
        incomplete(lacking.id)
    }
    Connections {
        target: Cerdr
        function onModsChanged() { Qt.callLater(root.find) }
    }
    Timer {
        id: giveUp
        interval: 5000
        onTriggered: root.waiting = []
    }
    function change(what, p) {
        if (busy) return
        busy = what === "swap" ? qsTr("正在换…") : qsTr("正在卸载…")
        removing = said = ""
        const others = Object.assign({}, failed)  // 其余的原因还在
        delete others[key(p)]
        failed = others
        Shell.packages(what, { kind: p.kind, id: p.id }, (ok, error) => {
            if (error) failed = Object.assign({}, failed, { [key(p)]: error })
            else untick([p])
            refresh()
        })
    }
    function remove(p) {
        if (removing === key(p)) return change("remove", p)
        removing = key(p)
    }

    // 能不能勾
    function offered(p) {
        const one = adding ? p : updates[key(p)]
        return !!one && !one.problem && one.state !== "same"
    }
    function toggle(index) {
        const p = rows[index]
        if (!p || busy || !offered(p)) return
        ticked = Object.assign({}, ticked, { [key(p)]: !ticked[key(p)] })
    }
    function untick(some) {
        const on = Object.assign({}, ticked)
        for (const p of some) delete on[key(p)]
        ticked = on
    }
    function toggleAll() {
        if (busy || able.length === 0) return
        const on = Object.assign({}, ticked), yes = chosen.length < able.length
        for (const p of able) on[key(p)] = yes
        ticked = on
    }
    // 只看其中一部分
    function narrow(change) {
        change()
        current = -1
        removing = ""
        keys.forceActiveFocus()
    }
    // 内容变了，仍然停在原来的地方
    function renew(change) {
        const y = list.contentY
        change()
        list.forceLayout()
        list.contentY = y
        list.returnToBounds()
    }
    function move(step) {
        if (rows.length === 0) return
        const next = current + step
        current = next < 0 ? (adding ? -1 : 0) : Math.min(next, rows.length - 1)
        if (current >= 0) list.positionViewAtIndex(current, ListView.Contain)
        takeFocus()
    }
    function edition(p) { return p.version || p.date }
    // 名称下面的一行：现在是什么情况
    function about(p) {
        const update = updates[key(p)]
        if (!adding) {
            if (!p.from) return qsTr("自己放进来的，不在这里更新")
            if (update) return edition(p) === edition(update) ? qsTr("已经安装，有更新：%1").arg(edition(p)) : qsTr("有更新：%1 → %2").arg(edition(p)).arg(edition(update))
            return p.version ? qsTr("%1（%2），来自 %3").arg(p.version).arg(p.date).arg(p.from) : qsTr("%1，来自 %2").arg(p.date).arg(p.from)
        }
        if (p.state === "same") return qsTr("已经安装")
        if (p.state === "update") return qsTr("已经安装，有更新：%1").arg(edition(p))
        if (p.state === "switch") return p.version ? qsTr("现在装的是最新的。安装以后换成稳定版，跟着它更新") : qsTr("现在装的是稳定版。安装以后换成最新的，跟着它更新")
        if (p.state === "other") return qsTr("已经有同名的，不是从这里安装的。安装以后换掉它，原来的留作上一版")
        return p.date
    }

    component Tick: Item {
        id: tick
        property alias text: words.text
        property alias checked: mark.checked
        property alias partial: mark.partial
        signal clicked()
        width: words.x + words.implicitWidth
        height: 24
        CheckMark {
            id: mark
            anchors.verticalCenter: parent.verticalCenter
            enabled: tick.enabled
        }
        PartText {
            id: words
            look: box.box.look
            x: mark.width + 10
            anchors.verticalCenter: parent.verticalCenter
        }
        MouseArea {
            anchors.fill: parent
            onClicked: tick.clicked()
        }
    }
    Item {
        id: keys
        Keys.onPressed: e => root.press(e)
    }
    function press(e) {
        e.accepted = true
        if (e.key === Qt.Key_Escape) close()
        else if (e.key === Qt.Key_Up) move(-1)
        else if (e.key === Qt.Key_Down) move(1)
        else if (e.isAutoRepeat) return
        else if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) show(!adding)
        else if (e.key === Qt.Key_Space) toggle(current)
        else if (e.key === Qt.Key_A && e.modifiers === Qt.ControlModifier) toggleAll()
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) install()
    }

    DialogBox {
        id: box
        anchors.fill: parent
        boxWidth: Math.min(600, width - 16)
        visible: root.shown
        name: "packages"
        title: qsTr("安装和更新")
        note: root.adding ? qsTr("mod 是在 cerdr 里运行的程序，layout 也可以带有程序，请只安装你信任的。") : ""
        chosen: -1
        buttons: {
            const all = [{ name: "close", text: qsTr("关闭") }]
            if (!root.adding) all.push({ name: "check", text: qsTr("检查更新"), disabled: !!root.busy || !root.installed.some(p => p.from) })
            if (root.adding || root.chosen.length > 0)
                all.push({ name: "install", disabled: !!root.busy || root.chosen.length === 0,
                           text: root.adding ? qsTr("安装选中的 %1 个").arg(root.chosen.length) : qsTr("更新选中的 %1 个").arg(root.chosen.length) })
            return all
        }
        onPressed: index => {
            const name = buttons[index].name
            if (name === "close") root.close()
            else if (name === "check") root.check()
            else root.install()
        }

        ChoiceRow {
            options: [{ value: false, text: qsTr("已经安装的"), name: "packagesInstalled" }, { value: true, text: qsTr("从仓库安装"), name: "packagesAdd" }]
            value: root.adding
            onChosen: value => root.show(value)
        }
        Item { width: 1; height: 10 }
        Item {
            visible: root.adding
            width: parent.width
            height: 42
            InputField {
                id: address
                objectName: "packagesAddress"
                anchors { left: parent.left; right: lookButton.left; rightMargin: 8 }
                height: 32
                hint: qsTr("git 仓库的地址，可以加上 #目录")
                onAccepted: root.lookAt()
                Keys.onPressed: e => {
                    if ([Qt.Key_Escape, Qt.Key_Down, Qt.Key_Tab, Qt.Key_Backtab].includes(e.key)) root.press(e)
                    else e.accepted = false
                }
            }
            TextButton {
                id: lookButton
                objectName: "packagesLook"
                anchors.right: parent.right
                height: 32
                enabled: !root.busy
                text: qsTr("查看")
                onClicked: root.lookAt()
            }
        }
        Flow {
            visible: root.adding
            width: parent.width
            bottomPadding: 10
            spacing: 8
            Repeater {
                model: root.official
                TextButton {
                    required property var modelData
                    objectName: modelData.name
                    enabled: !root.busy
                    text: modelData.text
                    onClicked: {
                        address.text = modelData.from
                        root.lookAt()
                    }
                }
            }
        }
        Item {
            visible: root.adding && root.stable !== ""
            width: parent.width
            height: versions.height + 8
            ChoiceRow {
                id: versions
                options: [{ value: false, text: qsTr("稳定版 %1").arg(root.stable), name: "packagesStable" },
                          { value: true, text: root.branch ? qsTr("最新（%1）").arg(root.branch) : qsTr("最新"), name: "packagesLatest" }]
                value: root.latest
                onChosen: value => { if (value !== root.latest) root.lookAt(value) }
            }
        }
        PartText {
            objectName: "packagesSaid"
            look: box.box.look
            detail: true
            width: parent.width
            visible: text !== ""
            bottomPadding: 6
            wrapMode: Text.Wrap
            meaning: root.wrong && !root.busy ? Cerdr.theme.error : undefined
            text: root.busy || root.said || (!root.adding && root.installed.length === 0 ? qsTr("还没有另外安装的 mod 和 layout。") : "")
        }
        Flow {
            objectName: "packagesFilter"
            width: parent.width
            leftPadding: 8
            topPadding: 2
            bottomPadding: 8
            spacing: 20
            visible: root.several || root.bothKinds || root.someFresh
            Tick {
                objectName: "packagesAll"
                visible: root.several
                enabled: !root.busy && root.able.length > 0
                text: qsTr("全选")
                checked: root.chosen.length > 0
                partial: checked && root.chosen.length < root.able.length
                onClicked: root.toggleAll()
            }
            ChoiceRow {
                visible: root.bothKinds
                options: [{ value: "", text: qsTr("全部"), name: "packagesAny" }, { value: "mod", text: qsTr("mod"), name: "packagesMods" }, { value: "layout", text: qsTr("layout"), name: "packagesLayouts" }]
                value: root.kind
                onChosen: value => root.narrow(() => root.kind = value)
            }
            Tick {
                objectName: "packagesFresh"
                visible: root.someFresh
                text: qsTr("只看没有安装的")
                checked: root.fresh
                onClicked: root.narrow(() => root.fresh = !root.fresh)
            }
        }
        PartText {
            objectName: "packagesNone"
            look: box.box.look
            detail: true
            visible: root.rows.length === 0 && root.all.length > 0
            leftPadding: 8
            bottomPadding: 6
            text: qsTr("没有符合的。")
        }
        Item {
            width: parent.width
            height: Math.min(list.contentHeight, Math.max(80, root.height - 24 - box.around - y))  // 放不下时可以滚动
            ListView {
                id: list
                objectName: "packagesList"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.rows
                delegate: ListRow {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property string itsKey: root.key(modelData)
                    readonly property bool offered: root.offered(modelData)
                    readonly property var update: root.adding ? modelData : root.updates[itsKey]
                    readonly property string problem: root.failed[itsKey] || modelData.problem || update && update.problem || ""
                    readonly property bool mine: !root.adding && !!modelData.from
                    objectName: "package-" + itsKey
                    width: list.width
                    height: texts.height + 14
                    selected: root.current === index
                    hovered: mouseOver && offered
                    fill: selected ? Cerdr.theme.selected : hovered ? Cerdr.theme.hover : "transparent"

                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.toggle(row.index)
                    }
                    CheckMark {
                        objectName: "packageCheck"
                        visible: root.adding || !!root.updates[row.itsKey]
                        x: 8
                        y: texts.y + (label.height - height) / 2
                        enabled: row.offered && !root.busy
                        checked: !!root.ticked[row.itsKey] && row.offered
                    }
                    Icon {
                        id: icon
                        objectName: "packageIcon"
                        x: root.adding || Object.keys(root.updates).length > 0 ? 34 : 8
                        y: texts.y + (label.height - height) / 2
                        width: 16; height: 16
                        source: row.modelData.kind + ".svg"
                        color: row.look.text ?? Cerdr.theme.icon
                    }
                    Column {
                        id: texts
                        anchors { left: icon.right; leftMargin: 10; right: buttons.left; rightMargin: 8 }
                        y: 7
                        spacing: 2
                        PartText {
                            id: label
                            look: row.look
                            width: parent.width
                            text: row.modelData.title
                            elide: Text.ElideRight
                        }
                        PartText {
                            look: row.look
                            detail: true
                            ink: Cerdr.theme.text
                            visible: text !== ""
                            width: parent.width
                            text: row.modelData.description || ""
                            wrapMode: Text.Wrap
                        }
                        PartText {
                            objectName: "packageAbout"
                            look: row.look
                            detail: true
                            meaning: row.problem ? Cerdr.theme.error : undefined
                            width: parent.width
                            text: row.problem || root.about(row.modelData)
                            wrapMode: Text.WrapAnywhere
                        }
                    }
                    Row {
                        id: buttons
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        spacing: 6
                        TextButton {
                            objectName: "packageSwap"
                            visible: !root.adding && !!row.modelData.previous
                            enabled: !root.busy && !(row.modelData.previous && row.modelData.previous.problem)
                            text: qsTr("换回上一版")
                            onClicked: root.change("swap", row.modelData)
                        }
                        TextButton {
                            objectName: "packageRemove"
                            visible: row.mine
                            enabled: !root.busy
                            text: root.removing === row.itsKey ? qsTr("确定卸载") : qsTr("卸载")
                            onClicked: root.remove(row.modelData)
                        }
                    }
                }
            }
            ScrollMark { area: list }
        }
    }
}
