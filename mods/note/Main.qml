import QtQuick
import Cerdr
import "marks.js" as Marks

// 笔记。每个 worktree 一份，由后台决定放在哪里，不在 worktree 里面。平时是预览，按 e 编辑，自动保存。
// 内容总在文本框 box 中，预览时也是。
Panel {
    id: root
    objectName: "note"

    property string folder: ""     // 这个 worktree 的笔记所在的目录，它和其中的 note.md 可能还不存在；还不知道时为空
    property string next: ""       // 工作区转到了别的 worktree，保存以后换成它的
    property bool loaded: false
    property bool editing: false
    property string version: ""    // 修改是从哪个版本开始的，没有文件时为空
    property string synced: ""     // 那个版本的内容，写法与文本框的相同
    property bool saving: false
    property string trouble: ""    // changed（在别处改过）或 failed
    property string message: ""
    property string note: ""       // 与保存无关的说明，例如图片不能粘贴

    readonly property string path: folder ? folder + "/note.md" : ""
    readonly property bool empty: box.text.trim() === ""
    readonly property bool pending: loaded && box.text !== synced
    readonly property bool reading: loaded && !editing && !empty

    file: path
    background: Qt.alpha(Cerdr.theme.background, 1)  // 预览的网页也不透明
    focusItem: editing ? box : reading && web.ready ? web : keys
    shortcuts: editing ? [{ keys: "Esc", text: qsTr("回到预览") }]
             : [{ keys: "e", text: qsTr("编辑") }].concat(reading ? [{ keys: "Ctrl+F", text: qsTr("查找") }] : [])
    dirty: pending && trouble !== ""  // 平时关闭前会保存，不用询问
    dirtyReason: qsTr("笔记还没有保存")
    watchedFiles: path ? [path] : []
    onFileChanged: refresh()
    onVisibleChanged: if (!visible) save()
    onLeaving: save()
    onReadingChanged: if (reading) draw(-1)
    onFocusItemChanged: if (activeFocus) focusItem.forceActiveFocus()

    readonly property string place: workspace ? workspace.folder : ""
    onPlaceChanged: locate()
    Component.onCompleted: locate()

    // ---- 是哪一份 ----
    function locate() {
        if (place === "") return
        const asked = place
        ownFolder(r => {
            if (asked !== place) return
            if (r.error !== "") return complain(r.error)
            next = r.folder
            move()
        })
    }
    function move() {
        if (next === folder) return
        if (pending) return save()  // 保存以后再来
        loaded = false
        editing = false
        folder = next
        trouble = ""
        refresh()
    }

    // ---- 读取和保存 ----
    function refresh() {
        const at = path
        if (at === "" || saving) return
        readFile(at, r => {
            if (at !== path || saving) return
            if (r.code === "no_file") r = { error: "", text: "", version: "" }
            if (r.error !== "") return loaded ? undefined : complain(r.error)
            const text = r.text.replace(/\r\n?/g, "\n")
            if (loaded && r.version === version) {  // 没有变，或者又改回来了
                if (trouble !== "changed") return
                trouble = ""
                save()
            } else if (pending && text !== box.text) trouble = "changed"
            else take(text, r.version)
        })
    }
    function take(text, from) {
        if (loaded) replace(text)
        else {
            box.text = text  // 从这里开始撤销，不能退回到别的笔记
            box.cursorPosition = box.length
        }
        version = from
        synced = box.text
        trouble = ""
        const shown = reading
        loaded = true
        if (shown) draw(-1)
        move()
    }
    // 只换掉不同的几行，因此光标留在原来的地方，也能撤销
    function replace(text) {
        const old = box.text.split("\n"), now = text.split("\n"), most = Math.min(old.length, now.length) - 1
        let a = 0, b = 0
        while (a < most && old[a] === now[a]) ++a
        while (b < most - a && old[old.length - 1 - b] === now[now.length - 1 - b]) ++b
        const size = lines => lines.reduce((n, l) => n + l.length + 1, 0)
        const start = size(old.slice(0, a)), end = box.length - size(old.slice(old.length - b))
        const put = now.slice(a, now.length - b).join("\n"), caret = box.cursorPosition
        box.remove(start, end)
        box.insert(start, put)
        if (caret > start && caret < end) box.cursorPosition = Math.min(caret, start + put.length)
    }
    // 没有内容时不留下文件
    function save() {
        delay.stop()
        if (!pending || saving || trouble === "changed") return
        const text = box.text, done = r => {
            saving = false
            if (r.code === "changed" || r.code === "gone") return refresh()
            if (r.error !== "") return complain(r.error)
            version = r.version || ""
            synced = text
            trouble = ""
            if (pending) delay.restart()
            move()
        }
        saving = true
        if (empty) removeFile({ path, version }, done)
        else writeFile({ path, text, version }, done)
    }
    function complain(error) {
        trouble = "failed"
        message = error
    }
    // 在别处改过，由用户选择用哪一份
    function settle(mine) {
        readFile(path, r => {
            if (r.error !== "" && r.code !== "no_file") return complain(r.error)
            if (!mine) return take((r.text || "").replace(/\r\n?/g, "\n"), r.version || "")
            version = r.version || ""
            trouble = ""
            save()
        })
    }

    // ---- 编辑和预览 ----
    // line 是预览时最上面的一行，0 表示全部看得见
    function edit(line) {
        if (!loaded || editing) return
        web.endFind()
        editing = true
        if (line > 0) {
            box.cursorPosition = box.text.split("\n").slice(0, line - 1).reduce((n, l) => n + l.length + 1, 0)
            scroll.contentY = Math.min(box.cursorRectangle.y, Math.max(0, scroll.contentHeight - scroll.height))
        }
    }
    function read() {
        save()
        const at = box.positionAt(0, scroll.contentY + box.topPadding), top = scroll.contentY > 0 ? box.text.slice(0, at).split("\n").length : 0
        editing = false
        draw(top)
    }
    function draw(line) {
        if (reading) web.tell("show", box.text, folder, String(fileUrl(folder + "/")), line)
    }
    // 剪贴板里是图片时存在笔记旁边，插入一行；不是图片时返回 false
    function paste() {
        const at = path
        return pasteImage(folder + "/images", r => {
            note = r.error
            if (r.error !== "" || at !== path) return
            const put = r.paths.map(p => `![${qsTr("图片")}](images/${p.split("/").pop()})`).join("\n")
            swap({ from: box.selectionStart, to: box.selectionEnd, put, select: [put.length, put.length] })
            if (editing) return
            save()  // 期间已经回到预览
            draw(-1)
        })
    }
    // 撤销时单独算一步。只插入时会与刚输入的字合在一起，因此连同前一个字一起换掉
    function swap(change) {
        const text = box.text, before = text[change.from - 1]
        const from = change.from - (change.from < change.to || !before || before === "\n" ? 0 : /[\udc00-\udfff]/.test(before) ? 2 : 1)
        box.select(from, change.to)
        box.cursorSelection.text = text.slice(from, change.from) + change.put
        box.select(change.from + change.select[0], change.from + change.select[1])
    }
    function apply(change) {
        swap(change)
        box.forceActiveFocus()
    }

    // 网页中的部分告诉这里发生了什么，见 page.js
    QtObject {
        id: backend
        function edit(line) { root.edit(line) }
        function follow(url, path, line) {
            if (url !== "") Cerdr.trigger("click.url", { url })
            else Cerdr.trigger("click.path", { path, line })
        }
        function cannotRead() { root.complain(qsTr("没有下载预览需要的库，因此不能预览。运行 scripts/setup.sh 以后重新构建")) }
    }
    Timer {
        id: delay
        interval: 1000
        onTriggered: root.save()
    }

    // ---- 界面 ----
    Item {
        id: tools
        visible: root.loaded && (root.editing || !root.empty)
        width: parent.width
        height: visible ? Math.max(buttons.visible ? buttons.height : 0, mode.height) + 12 : 0

        Flow {
            id: buttons
            visible: root.editing
            anchors { left: parent.left; right: mode.left; top: parent.top; leftMargin: 8; rightMargin: 8; topMargin: 6 }
            spacing: 4
            Repeater {
                model: [
                    { name: qsTr("加粗"), make: (t, a, b) => Marks.around(t, a, b, "**") },
                    { name: qsTr("链接"), make: Marks.link },
                    { name: qsTr("标题"), make: (t, a, b) => Marks.prefix(t, a, b, "## ", Marks.isHeading) },
                    { name: qsTr("列表"), make: (t, a, b) => Marks.prefix(t, a, b, "- ", Marks.isList) },
                    { name: qsTr("任务"), make: (t, a, b) => Marks.prefix(t, a, b, "- [ ] ", Marks.isTask) },
                    { name: qsTr("代码"), make: Marks.code }
                ]
                TextButton {
                    required property var modelData
                    required property int index
                    objectName: "noteTool-" + index
                    text: modelData.name
                    padding: 5
                    onClicked: root.apply(modelData.make(box.text, box.selectionStart, box.selectionEnd))
                }
            }
        }
        TextButton {
            id: mode
            objectName: "noteMode"
            anchors { right: parent.right; top: parent.top; rightMargin: 8; topMargin: 6 }
            text: root.editing ? qsTr("预览  Esc") : qsTr("编辑  e")
            onClicked: {
                root.editing ? root.read() : root.edit(0)
                root.focusItem.forceActiveFocus()  // 按钮自己不接收键盘
            }
        }
    }
    NoticeBar {
        id: notice
        anchors { left: parent.left; right: parent.right; top: tools.bottom }
        text: root.trouble === "changed" ? qsTr("笔记在别处改过了，你的修改还没有保存。") : root.trouble === "failed" ? root.message : root.note
        choices: root.trouble === "changed" ? [
            { text: qsTr("使用别处的"), action: () => root.settle(false) },
            { text: qsTr("用我的覆盖"), action: () => root.settle(true) }
        ] : [{ text: qsTr("知道了"), action: () => root.trouble = root.note = "" }]
    }
    WebPage {
        id: web
        objectName: "notePage"
        page: Qt.resolvedUrl("page.html")
        host: backend
        anchors { left: parent.left; right: parent.right; top: notice.bottom; bottom: parent.bottom }
        visible: root.reading
        onRestarted: root.draw(-1)
        onFailed: message => console.warn("笔记的网页中出错：" + message)
    }
    Flickable {
        id: scroll
        anchors { left: parent.left; right: parent.right; top: notice.bottom; bottom: parent.bottom }
        visible: root.loaded && root.editing
        contentHeight: box.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        function follow(r) {
            if (r.y < contentY) contentY = r.y
            else if (r.y + r.height > contentY + height) contentY = r.y + r.height - height
        }
        TextEdit {
            id: box
            objectName: "noteText"
            width: scroll.width
            height: Math.max(implicitHeight, scroll.height)
            padding: 16
            topPadding: 8
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: Cerdr.theme.text
            selectionColor: Cerdr.theme.accentBackground
            selectedTextColor: Cerdr.theme.textStrong
            font { family: Cerdr.theme.terminalFont; pointSize: Cerdr.theme.terminalFontSize }
            onTextChanged: if (root.editing) delay.restart()
            onCursorRectangleChanged: if (root.editing) scroll.follow(cursorRectangle)
            Keys.onPressed: e => {
                if (e.key === Qt.Key_Escape) root.read()
                else if (!e.matches(StandardKey.Paste) || !root.paste()) return
                e.accepted = true
            }
        }
    }
    Rectangle {  // 现在在哪一部分
        visible: scroll.visible && scroll.contentHeight > scroll.height
        x: parent.width - width - 2
        y: scroll.y + scroll.visibleArea.yPosition * scroll.height
        width: 6
        height: Math.max(24, scroll.visibleArea.heightRatio * scroll.height)
        radius: 3
        color: Cerdr.theme.scrollbar
    }
    Item {
        id: hint
        objectName: "noteHint"
        anchors { left: parent.left; right: parent.right; top: notice.bottom; bottom: parent.bottom }
        visible: root.loaded && !root.editing && root.empty
        Text {
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 48)
            text: qsTr("还没有笔记，按 e 开始写")
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.fontSize
        }
        MouseArea {
            anchors.fill: parent
            onClicked: {
                root.edit(0)
                box.forceActiveFocus()
            }
        }
    }
    Item {  // 没有内容，或者网页还没有准备好时，由它接收按键
        id: keys
        Keys.onPressed: e => {
            if (e.key !== Qt.Key_E || e.modifiers !== Qt.NoModifier) return
            e.accepted = true
            root.edit(0)
        }
    }
}
