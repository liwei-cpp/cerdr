import QtQuick
import Cerdr
import "changes.js" as Changes

// 审阅 git 仓库中的改动（diff.view）。点击一行可以写意见；agent 在等结果时提交给它，否则填入它的终端。
// 也用来确认 agent 准备写入的一个文件（edit.confirm）：同意，或者写下意见让它重改。
Panel {
    id: root
    objectName: "review"

    property string project: ""       // 仓库的根目录
    property var files: []
    property var rows: []
    property int digits: 3         // 行号的位数
    property bool loading: false
    property string problem: ""
    property int loads: 0          // 只使用最后一次读取的结果
    property string checked: ""    // 已经读取过改动的调用
    property bool stale: false     // 读取以后，其中的文件又有变化
    property var watched: ({})     // 已经开始留意的文件
    // 确认写入。用户决定以后面板还会留着，等待下一处修改；outcome 说明上一处的结果
    readonly property bool confirming: input.after !== undefined
    readonly property bool idle: confirming && call === ""
    property string outcome: ""

    property var comments: []      // 每项有 file、line、side、code、text，lost 表示那一行已经不在了
    property string summary: ""
    property string editing: ""    // 正在哪一行写意见
    property var target: null      // 那一行的内容
    property int changing: -1      // 正在修改第几条，-1 表示新写一条
    property string draft: ""
    property bool takesFocus: false
    property int opened: -1        // 从第几行打开了文件。这里可能因此变小，那一行仍要看得见

    readonly property var notesAt: {
        const found = {}
        comments.forEach((c, i) => {
            const key = c.lost ? "lost" : Changes.keyOf(c)
            found[key] = (found[key] || []).concat(i)
        })
        return found
    }
    readonly property string base: input.base || "HEAD"
    readonly property int count: comments.length + (draft.trim() !== "" && changing < 0 ? 1 : 0)
    readonly property bool empty: count === 0 && summary.trim() === ""
    // 用户自己打开时，把意见交给这个工作区里的 agent
    readonly property var agent: workspace ? workspace.terminals.find(t => t.agent) || null : null

    title: confirming ? qsTr("确认文件修改") : qsTr("审阅")
    shortcuts: editing !== "" ? [{ keys: "Ctrl+Enter", text: qsTr("写好这一条意见") }, { keys: "Esc", text: qsTr("放弃这一条意见") }]
             : idle ? [] : [{ keys: "Ctrl+Enter", text: qsTr("在最下面写好总体意见以后，提交全部意见") }]
    dirty: !empty && !idle
    dirtyReason: count > 0 ? qsTr("有 %1 条意见还没有提交").arg(count) : qsTr("总体意见还没有提交")

    Component.onCompleted: {
        const s = savedState && (!confirming || savedState.call === call) ? savedState : {}
        checked = confirming ? call : ""
        comments = s.comments || []
        summary = s.summary || ""
        overall.text = summary
        load()
    }
    watchedFiles: confirming || project === "" ? [] : files.map(f => project + "/" + f.path)
    onFileChanged: path => {  // 开始留意时也通知一次，那一次不算
        if (watched[path]) stale = true
        watched[path] = true
    }
    onInputChanged: Qt.callLater(load)
    onCallChanged: {
        if (call !== "") Qt.callLater(load)
        else if (confirming) forget()
    }

    // 意见只针对这一次修改
    function forget() {
        discard()
        comments = []
        overall.text = ""
        save()
    }
    function loadChange() {
        if (call !== "" && checked !== call) {
            checked = call
            outcome = ""
            forget()
        }
        const folder = (input.folder || workspace.folder) + "/"
        const found = Changes.single(input.file.startsWith(folder) ? input.file.slice(folder.length) : Cerdr.shortPath(input.file),
                                     Cerdr.compare(input.before, input.after))
        problem = ""
        files = found.files
        rows = found.rows
        digits = Math.max(3, String(found.last || 0).length)
        view.positionViewAtBeginning()
    }

    function load() {
        if (confirming) return loadChange()
        const mine = ++loads
        loading = true
        exec(Changes.command(input.repo || workspace.folder, base), r => {
            if (mine !== loads) return
            loading = false
            problem = r.error ? r.error
                    : r.code === 10 ? qsTr("%1 不在 git 仓库中").arg(input.repo || workspace.folder)
                    : r.code === 11 ? qsTr("仓库中没有版本 %1").arg(base)
                    : r.code !== 0 && !r.truncated ? r.err.trim() || qsTr("无法读取改动") : ""
            const found = problem ? { files: [], rows: [] } : Changes.parse(r.out)
            // 没有可以审阅的内容时直接告诉 agent，不打扰用户
            const first = call !== "" && checked !== call
            checked = call
            if (first && empty && problem) return fail(problem)
            if (first && empty && found.files.length === 0)
                return fail(qsTr("与 %1 相比没有改动。如果已经提交，用 --base 指定更早的版本").arg(base))
            if (r.truncated) found.rows.push({ kind: "note", text: qsTr("改动太多，后面的没有显示") })
            const y = view.contentY
            project = ""  // 从现在起重新留意，之前的变化已经读到了
            watched = {}
            stale = false
            files = found.files
            project = found.root || ""
            rows = found.rows
            digits = Math.max(3, String(found.last || 0).length)
            view.contentY = Math.max(view.originY, Math.min(y, view.originY + view.contentHeight - view.height))
            if (comments.length > 0 && !problem) comments = Changes.relocate(comments, rows)
        })
    }
    // 用能打开它的 mod 打开，与在终端里点击它相同
    function openFile(file, line, index) {
        opened = index
        Cerdr.trigger("click.path", { path: project + "/" + file, line: line })
    }
    function canOpen(file) { return !confirming && files.some(f => f.path === file && !f.gone) }
    function save() { savedState = { comments: comments, summary: summary, call: confirming ? call : "" } }

    // ---- 意见 ----

    function begin(key, row, index, text) {
        commit()
        takesFocus = true
        target = row
        changing = index
        draft = text
        editing = key
    }
    function write(key, row) { if (editing !== key && !idle) begin(key, row, -1, "") }
    function change(index) {
        const c = comments[index]
        begin(c.lost ? "lost" : Changes.keyOf(c), c, index, c.text)
    }
    function discard() {
        editing = ""
        draft = ""
        changing = -1
        target = null
    }
    // 保存正在写的意见，改为空时删除
    function commit() {
        if (editing === "") return
        const text = draft.trim(), list = comments.slice(), t = target, i = changing
        discard()
        if (i >= 0 && text) list[i] = Object.assign({}, list[i], { text: text })
        else if (i >= 0) list.splice(i, 1)
        else if (text) list.push({ file: t.file, line: t.line, side: t.side, code: t.text, text: text, lost: false })
        comments = list
        save()
    }
    function remove(index) {
        commit()
        comments = comments.filter((c, i) => i !== index)
        save()
    }
    onAgreed: empty ? decide(true) : Cerdr.notify(qsTr("已经写了意见。要同意写入，请先去掉意见"))

    // 决定是否写入。写了意见时不写入，交给 agent 重改
    function decide(accept) {
        commit()
        const text = summary.trim(), output = { accept: accept && empty }
        if (text) output.summary = text
        if (comments.length > 0) output.comments = comments.map(c => ({ line: c.line, side: c.side, code: c.code, text: c.text }))
        outcome = output.accept ? qsTr("已经同意") : empty ? qsTr("已经拒绝") : qsTr("意见已经交给 %1").arg(input.agent)
        complete(output)
    }
    function submit() {
        // 按 Ctrl+回车时只提交写好的意见，同意写入要点击按钮
        if (confirming) return empty || idle ? undefined : decide(false)
        commit()
        const text = summary.trim()
        const list = comments.map(c => ({ file: c.file, line: c.line, side: c.side, code: c.code, text: c.text }))
        if (call !== "") return complete(text ? { summary: text, comments: list } : { comments: list })
        if (empty) return
        if (agent) {
            agent.paste(Changes.asText(list, text))
        } else {
            clipboard.text = Changes.asText(list, text)
            clipboard.selectAll()
            clipboard.copy()
            Cerdr.notify(qsTr("意见已经复制，可以粘贴给 agent"))
        }
        complete()
    }

    function reveal(index) {
        Qt.callLater(() => {
            view.forceLayout()
            view.positionViewAtIndex(index, ListView.Contain)
        })
    }

    // ---- 界面 ----

    readonly property bool wide: options.files === "auto" ? width >= 640 : options.files === "left"  // 文件列表在左边
    Look { id: fileLook; part: "file" }
    readonly property real fileHeight: Math.max(20, fileLook.height ?? 26)
    readonly property int topFile: {  // 正在看的文件
        const at = view.indexAt(10, view.contentY + 1)
        let found = 0
        files.forEach((f, i) => { if (f.row >= 0 && f.row <= at) found = i })
        return found
    }

    TextEdit { id: clipboard; visible: false }
    FontMetrics {
        id: metrics
        font { family: Cerdr.theme.terminalFont; pixelSize: Cerdr.theme.fontSize - 1 }
    }

    Part {
        id: head
        name: "bar"
        width: parent.width
        height: Math.max(28, look.height ?? 34)
        fill: Cerdr.theme.sidebar
        PartText {
            id: about
            look: head.look
            ink: Cerdr.theme.text
            objectName: "about"
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            text: root.confirming ? (root.input.create ? qsTr("%1 准备新建这个文件") : qsTr("%1 准备修改这个文件")).arg(root.input.agent)
                  : root.loading && root.files.length === 0 ? qsTr("正在读取…")
                  : qsTr("%1 个文件有改动").arg(root.files.length) + (root.base === "HEAD" ? "" : qsTr("，与 %1 比较").arg(root.base))
        }
        Counts {
            anchors { left: about.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
            added: root.files.reduce((n, f) => n + f.added, 0)
            removed: root.files.reduce((n, f) => n + f.removed, 0)
        }
        PartText {
            look: head.look
            detail: true
            objectName: "acceptKeys"
            visible: root.confirming && !root.idle && root.empty && !!Cerdr.shortcuts["edit.accept"] && x > about.x + about.width + 90
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            text: qsTr("%1 同意").arg(Cerdr.shortcuts["edit.accept"])
        }
        PartText {
            look: head.look
            detail: true
            size: Cerdr.theme.fontSize
            meaning: root.stale && !again.hovered ? Cerdr.theme.accent : undefined
            ink: again.hovered ? Cerdr.theme.textStrong : Cerdr.theme.textDim
            objectName: "refresh"
            visible: !root.confirming
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            text: root.stale ? qsTr("又有改动，刷新") : qsTr("刷新")
            HoverHandler { id: again }
            TapHandler { onTapped: root.load() }
        }
    }

    // 文件列表
    Part {
        id: side
        name: "fileList"
        visible: root.files.length > 0 && !root.confirming
        y: head.height
        width: root.wide ? Math.min(240, root.width * 0.3) : root.width
        height: !visible ? 0 : root.wide ? root.height - head.height - foot.height : Math.min(names.contentHeight, 5 * (root.fileHeight + names.spacing))
        fill: Cerdr.theme.sidebar
        ListView {
            id: names
            objectName: "files"
            anchors.fill: parent
            clip: true
            spacing: fileLook.spacing ?? 0
            boundsBehavior: Flickable.StopAtBounds
            model: root.files
            delegate: Part {
                id: entry
                required property var modelData
                required property int index
                objectName: "file"
                width: names.width
                height: root.fileHeight
                name: "file"
                hovered: over.hovered
                selected: index === root.topFile
                fill: selected ? Cerdr.theme.selected : hovered ? Cerdr.theme.hover : "transparent"
                HoverHandler { id: over }
                TapHandler { onTapped: view.positionViewAtIndex(entry.modelData.row, ListView.Beginning) }
                PartText {
                    look: entry.look
                    ink: Cerdr.theme.text
                    size: Cerdr.theme.smallFontSize
                    anchors { left: parent.left; leftMargin: entry.look.padding ?? 12; right: numbers.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: entry.modelData.path
                    elide: Text.ElideLeft  // 文件名比目录重要
                }
                Counts {
                    id: numbers
                    anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    added: entry.modelData.added
                    removed: entry.modelData.removed
                }
            }
        }
    }

    ListView {
        id: view
        objectName: "changes"
        x: root.wide && side.visible ? side.width : 0
        y: root.wide ? head.height : side.y + side.height
        width: root.width - x
        height: foot.y - y
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        onHeightChanged: {
            if (root.opened >= 0) root.reveal(root.opened)
            root.opened = -1
        }
        model: root.rows
        header: Column {  // 原来那一行已经不在的意见
            width: view.width
            Repeater {
                model: root.notesAt["lost"] || []
                Note {
                    required property int modelData
                    visible: root.changing !== modelData
                    x: 12
                    width: view.width - 24
                    showPlace: true
                    comment: root.comments[modelData] || ({ text: "" })
                    onEdit: root.change(modelData)
                    onRemove: root.remove(modelData)
                }
            }
            Loader {
                active: root.editing === "lost"
                visible: active
                x: 12
                width: view.width - 24
                sourceComponent: Editor { review: root }
            }
        }
        delegate: ChangeRow {
            width: view.width
            review: root
            numberWidth: metrics.advanceWidth("0") * root.digits
        }
    }
    Text {
        objectName: "nothing"
        visible: !root.loading && root.rows.length === 0
        anchors.centerIn: view
        width: view.width - 48
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: root.problem || qsTr("没有改动")
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }

    Part {
        id: foot
        name: "bar"
        anchors.bottom: parent.bottom
        width: parent.width
        height: Math.max(overall.height, buttons.height, 28) + 16
        fill: Cerdr.theme.sidebar
        Field {
            id: overall
            objectName: "summary"
            anchors { left: parent.left; leftMargin: 10; right: buttons.left; rightMargin: 10; bottom: parent.bottom; bottomMargin: 8 }
            visible: !root.idle
            hint: root.confirming ? (root.width < 560 ? qsTr("意见") : qsTr("不同意时，可以写下意见")) : root.width < 480 ? qsTr("总体意见") : qsTr("总体意见，可以不填")
            onTextChanged: if (text !== root.summary) { root.summary = text; root.save() }
            onAccepted: root.submit()
        }
        PartText {
            look: foot.look
            detail: true
            size: Cerdr.theme.fontSize
            objectName: "outcome"
            visible: root.idle
            anchors { left: parent.left; leftMargin: 12; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            text: (root.outcome || qsTr("已经取消")) + qsTr("，等待下一处修改")
            elide: Text.ElideRight
        }
        Grid {
            id: buttons
            visible: !root.idle
            anchors { right: parent.right; rightMargin: 10; bottom: parent.bottom; bottomMargin: 8 }
            spacing: 8
            TextButton {
                objectName: "reject"
                visible: root.confirming && root.empty
                text: qsTr("拒绝")
                onClicked: root.decide(false)
            }
            TextButton {
                objectName: "accept"
                visible: root.confirming && root.empty
                primary: true
                text: qsTr("同意，写入")
                onClicked: root.decide(true)
            }
            TextButton {
                visible: root.call !== "" && !root.confirming
                text: qsTr("取消")
                onClicked: Cerdr.toggle("review")  // 写了意见时会先确认
            }
            TextButton {
                objectName: "submit"
                visible: !root.confirming || !root.empty
                primary: true
                enabled: root.call !== "" || !root.empty
                text: root.confirming ? (root.count > 0 ? qsTr("不写入，提交 %1 条意见").arg(root.count) : qsTr("不写入，提交意见"))
                      : root.call !== "" ? (root.empty ? qsTr("提交，没有意见") : root.count > 0 ? qsTr("提交 %1 条意见").arg(root.count) : qsTr("提交"))
                      : root.agent ? qsTr("填入终端") : qsTr("复制意见")
                onClicked: root.submit()
            }
        }
    }
}
