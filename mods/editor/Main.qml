import QtQuick
import Cerdr

// 编辑文本文件（text.edit），预览 Markdown（file.preview）。每个工作区一个，几个文件排成标签页。网页（page.html）中是
// VS Code 使用的编辑器 Monaco 和预览，只负责显示和修改；读写文件、标签页和提示都在这里。
Panel {
    id: root
    objectName: "editor"

    property var files: []        // 打开的文件，见 fileType
    property var current: null    // 正在显示的
    property var asking: null     // 有没保存的修改，正在问要不要关闭的
    property string note: ""      // 与正在显示的文件无关的说明，例如打不开
    property int handled: 0       // 处理过的 requests
    property bool saved: false    // 这次调用中保存过
    property string finished: ""  // 已经报告完成的调用
    property var compared: null   // 正在与别处改过的内容对比的文件
    property bool explaining: false  // 正在说明为什么不能检查语法
    property var trail: []        // 跳转时走过的地方 { path, line, column, via }，trailAt 是现在在第几处
    property int trailAt: 0

    // agent 在等用户改完的那个文件
    readonly property var wanted: call !== "" && call !== finished ? find(input.file) : null
    readonly property var changed: files.filter(f => f.dirty)
    readonly property bool comparing: compared !== null

    title: current ? (current.dirty ? "● " : "") + shortName(current.path) + (current.readOnly ? qsTr("（只读）") : "") : ""
    file: current ? current.path : ""
    focusItem: asking ? notice : web
    dirty: changed.length > 0
    dirtyReason: changed.length === 1 ? qsTr("“%1”有还没有保存的修改").arg(changed[0].name)
                                      : qsTr("%1 个文件有还没有保存的修改").arg(changed.length)
    keepOpen: files.some(f => f.mine || f.dirty)
    watchedFiles: files.map(f => f.path)
    shortcuts: keys.list
    onFileChanged: path => {
        const file = find(path)
        if (file) refresh(file)
    }
    onComparingChanged: if (!comparing) web.tell("endCompare")

    Component.onCompleted: {
        const s = savedState || {}
        handled = s.handled || 0
        saved = !!s.saved
        files = (s.files || []).map(f => fileType.createObject(root, f))
        current = find(s.current) || files[0] || null
        files.forEach(load)
        if (requests !== handled) follow()
    }
    onRequestsChanged: follow()

    Component {
        id: fileType
        QtObject {
            id: file
            property string path
            readonly property string name: path.split("/").pop()
            property string version      // 修改是从哪个版本开始的，保存时交回
            property var unsaved: null   // 没有保存的内容，没有修改时为 null
            property var at: null        // 光标和滚动的位置
            readonly property bool markdown: /\.(md|markdown)$/i.test(path)  // 可以预览
            property bool reading: false // 正在预览，而不是编辑
            property bool mine: true     // 用户自己打开的，不只是 agent 请用户改的
            property bool readOnly: false
            property bool dirty: unsaved !== null
            property bool saving: false
            property var then: null      // 保存成功以后做什么
            property string trouble: ""  // changed（在别处改过）、gone（已经删除）或 failed
            property string message: ""
            property string theirs: ""   // 别处改过以后的版本，已经不在时为空
            property var check: null     // 语法检查的结果，这一项和下面两项见 Languages.qml
            property string server: ""   // 正在检查它的语言服务器
            property string project: ""  // 那个语言服务器管的目录
            property bool asking: false
            property string via: ""      // 从项目里的这个文件跳到了项目以外，用它的语言服务器
            property bool passing: false // 跳转时路过的，跳到下一个文件时关闭，除非改过或者点过它的标签
            onDirtyChanged: if (dirty) passing = false
            onTroubleChanged: if (trouble !== "changed" && root.compared === file) root.compared = null
        }
    }

    // ---- 打开 ----
    function follow() {
        handled = requests
        saved = false
        if (input.file) open(input.file, input.line ? { line: input.line } : null, root.function === "file.preview")
        Qt.callLater(remember)
    }
    function find(path) { return files.find(f => f.path === path) || null }
    // at 是转到哪里 { line, column }，可以没有。jumped 是跳转时的 { via }，这不是 agent 请用户改的
    function open(path, at, reading, jumped) {
        const asked = jumped ? "" : call, known = find(path)
        if (known) {
            known.reading = reading && known.markdown
            if (asked === "") known.mine = true
            if (!jumped) known.passing = false
            show(known, at)
            return refresh(known, at)
        }
        readFile(path, r => {
            if (find(path)) return open(path, at, reading, jumped)
            if (r.error !== "") {
                if (asked !== "" && asked === call) return fail(r.error)
                note = r.error
                return
            }
            const file = fileType.createObject(root, { path, version: r.version, mine: asked === "", readOnly: !r.writable,
                                                       passing: !!jumped, via: jumped ? jumped.via : "" })
            file.reading = reading && file.markdown
            files = files.concat(file)
            web.tell("open", path, r.text, null, file.readOnly, null, file.via)
            show(file, at)
            if (jumped) files.filter(f => f.passing && f !== file).forEach(drop)
        })
    }
    function show(file, at) {
        note = ""
        asking = null
        compared = null
        explaining = false
        web.endFind()
        current = file
        if (at && !web.ready) file.at = at  // 网页载入以后，打开时转到这里
        reveal(file, at)
        Qt.callLater(remember)
    }
    // 在网页中显示。最后一项是文件所在目录的网址，用来找文档中的图片
    function reveal(file, at) {
        web.tell("show", file.path, at || null, file.reading, String(fileUrl(file.path.replace(/[^/]*$/, ""))))
    }
    function read(file, on) {
        file.reading = on
        show(file)
        if (activeFocus) web.forceActiveFocus()
    }
    function step(by) {
        if (files.length > 1) show(files[(files.indexOf(current) + by + files.length) % files.length])
    }
    // 重新打开窗口或者网页重新载入以后，从磁盘读取，再加上没有保存的修改
    function load(file) {
        readFile(file.path, r => {
            if (!files.includes(file)) return
            if (r.error !== "" && file.unsaved === null) {
                drop(file)
                note = r.error
                return
            }
            if (r.error !== "") {
                file.trouble = r.code === "no_file" ? "gone" : "failed"
                file.message = r.error
                file.theirs = ""
            } else if (file.unsaved !== null && r.version !== file.version) {
                file.trouble = "changed"
                file.theirs = r.version
            } else {
                file.version = r.version
            }
            file.readOnly = r.writable === false
            web.tell("open", file.path, r.text || "", file.unsaved, file.readOnly, file.at, file.via)
            if (file === current) reveal(file)
        })
    }
    // ---- 跳转 ----
    // 从 from 转到别处，例如定义。两者都是网页说明的 { line, column } 等，见 jump.js
    function jump(from, path, at) {
        const file = from ? find(from.path) : null
        if (!file) return
        trail = trail.slice(0, trailAt).concat(placed(from)).slice(-50)
        trailAt = trail.length
        open(path, at, false, { via: languages.guide(file, path) })
    }
    // by 是 -1（返回）或者 1（再往前）。现在的地方 from 也记下来，才能再回到这里
    function travel(by, from) {
        const to = trailAt + by
        if (!from || to < 0 || to >= trail.length) return
        const all = trail.slice(), place = all[to], known = find(place.path)
        all[trailAt] = placed(from)
        trail = all
        trailAt = to
        open(place.path, place, known !== null && known.reading, { via: place.via })
    }
    function placed(from) {
        const file = find(from.path)
        return { path: from.path, line: from.line, column: from.column, via: file ? file.via : "" }
    }

    // 网页重新载入了，正在做的事不会有结果
    function interrupted() {
        compared = null
        files.forEach(f => { f.saving = false; f.then = null })
    }
    // 可能在别处改过。没有自己的修改时换成新的内容，否则由用户决定
    function refresh(file, at) {
        readFile(file.path, r => {
            if (!files.includes(file) || file.saving) return
            if (r.code === "no_file") {
                file.trouble = "gone"
                file.theirs = ""
            } else if (r.error !== "") return
            else if (r.version === file.version) {  // 没有变，或者又改回来了
                if (file.trouble !== "failed") file.trouble = ""
            } else take(file, r, file.dirty && r.text !== file.unsaved, at)
        })
    }
    // keep：不能换掉用户的修改。用户可能正在输入，这里还不知道，因此最后由网页判断（host.taken 或 conflict）
    function take(file, r, keep, at) {
        if (keep) return conflict(file, r.version, r.text)
        web.tell("replace", file.path, r.text, r.version, r.text === file.unsaved)
        if (at) reveal(file, at)
    }
    function conflict(file, version, text) {
        file.trouble = "changed"
        file.theirs = version
        if (file === compared) web.tell("compare", file.path, text)
    }

    // ---- 保存 ----
    // 内容在网页中，先请它交过来（host.save）。保存成功后调用 then
    function save(file, then) {
        if (file.saving) return
        file.saving = true
        file.then = then || null
        web.tell("save", file.path)
    }
    function write(file, text, id) {
        writeFile({ path: file.path, text, version: file.version }, r => {
            file.saving = false
            if (r.error !== "") {
                file.trouble = r.code === "changed" || r.code === "gone" ? r.code : "failed"
                file.message = r.error
                if (file.trouble !== "failed") refresh(file)
                return
            }
            file.version = r.version
            file.trouble = ""
            if (file === wanted) saved = true
            web.tell("saved", file.path, id)
            Qt.callLater(remember)
        })
    }
    // 用户看到了说明，仍然要保存自己的。如果又有了新的改动，不会覆盖，而是再次说明
    function overwrite(file) {
        file.version = file.theirs
        save(file)
    }
    function useTheirs(file) {
        readFile(file.path, r => {
            if (r.code === "no_file") {
                file.trouble = "gone"
                file.theirs = ""
            } else if (r.error !== "") {
                file.trouble = "failed"
                file.message = r.error
            } else web.tell("replace", file.path, r.text, r.version, true)
        })
    }
    // 在同一处显示两份内容的不同
    function compare(file) {
        readFile(file.path, r => {
            if (file !== current || file.trouble !== "changed" || r.error !== "") return
            if (file.reading) read(file, false)  // 对比时可以修改
            compared = file
            conflict(file, r.version, r.text)
            if (activeFocus) web.forceActiveFocus()
        })
    }

    // ---- 关闭 ----
    function closeFile(file) {
        if (!file.dirty) return drop(file)
        show(file)
        asking = file
        if (activeFocus) notice.forceActiveFocus()
    }
    function drop(file) {
        if (file === wanted && files.length > 1) report()
        const i = files.indexOf(file)
        const rest = files.filter(f => f !== file)
        if (rest.length === 0) return close()
        asking = null
        files = rest
        web.tell("close", file.path)
        languages.stopUnused(file.server)
        if (current === file) show(rest[Math.min(i, rest.length - 1)])
        file.destroy()
        Qt.callLater(remember)
    }
    function report() {
        finished = call
        complete({ saved })
    }
    function finish() {
        const file = wanted
        report()
        // 只有它时，后台随后关闭整个面板
        if (files.length > 1 && !file.mine && !file.dirty) drop(file)
    }
    function answered() {
        asking = null
        if (activeFocus) web.forceActiveFocus()
    }

    // ---- 其它 ----
    function shortName(path) {
        const base = workspace ? workspace.folder + "/" : "/"
        return path.startsWith(base) ? path.slice(base.length) : Cerdr.shortPath(path)
    }
    function remember() {
        savedState = {
            handled, saved, current: current ? current.path : "",
            files: files.map(f => ({ path: f.path, version: f.version, unsaved: f.unsaved, at: f.at, reading: f.reading, mine: f.mine, via: f.via, passing: f.passing }))
        }
    }

    Shortcuts {
        id: keys
        file: root.current
        count: root.files.length
        comparing: root.comparing
        back: root.trailAt > 0
        forward: root.trailAt < root.trail.length - 1
    }

    // 网页中的部分告诉这里发生了什么，见 page.js
    QtObject {
        id: backend
        readonly property bool image: Cerdr.clipboardImage && root.current !== null && root.current.markdown && !root.current.readOnly
        function dirtyChanged(path, on) {
            const file = root.find(path)
            if (!file) return
            file.dirty = on
            if (!on) file.unsaved = null
            Qt.callLater(root.remember)
        }
        function unsaved(path, text) {
            const file = root.find(path)
            if (file && file.dirty) file.unsaved = text
            Qt.callLater(root.remember)
        }
        function placeChanged(path, line, column, top, read) {  // read 小于 0 表示不在预览
            const file = root.find(path)
            if (file) file.at = read < 0 ? { line, column, top } : { line, column, top, read }
            Qt.callLater(root.remember)
        }
        function mixed(path) {
            root.note = qsTr("“%1”混用了几种换行符，保存后会统一成一种").arg(path.split("/").pop())
        }
        // 网页已经换成新的内容
        function taken(path, version) {
            const file = root.find(path)
            if (!file) return
            file.version = version
            file.trouble = ""
            Qt.callLater(root.remember)
        }
        // 用户刚刚改过，没有换
        function conflict(path, version) {
            const file = root.find(path)
            if (file) root.conflict(file, version, null)
        }
        // 对比时用户已经看过别处的改动，因此保存就是选用自己的
        function saveCurrent() {
            if (root.comparing) root.overwrite(root.current)
            else if (root.current) root.save(root.current)
        }
        function save(path, text, id) {
            const file = root.find(path)
            if (file) root.write(file, text, id)
        }
        function saved(path) {
            const file = root.find(path), then = file ? file.then : null
            if (!then) return
            file.then = null
            then()
        }
        // 存在文档旁边的 images 目录里，插入的是相对的路径
        function pasteImage(path) {
            root.pasteImage(path.replace(/[^/]*$/, "images"), r => {
                if (r.error !== "") root.note = r.error
                else web.tell("insert", path, r.paths.map(p => `![${qsTr("图片")}](images/${p.split("/").pop()})`).join("\n"))
            })
        }
        // 语法检查
        function tellLanguage(server, message) { root.tellLanguage(server, message) }
        function checked(path, errors, warnings, unbuilt) {
            const file = root.find(path)
            if (file) languages.checked(file, errors, warnings, unbuilt)
        }
        function jump(from, path, at) { root.jump(from, path, at) }
        function travel(by, from) { root.travel(by, from) }
        function lend(path) { root.readFile(path, r => web.tell("lent", path, r.error || r.text)) }
        // 预览时按了 e
        function edit() { if (root.current && root.current.reading) root.read(root.current, false) }
        // 点击了预览中的链接
        function follow(url, path, line) {
            if (url !== "") Cerdr.trigger("click.url", { url })
            else Cerdr.trigger("click.path", { path, line })
        }
        function cannotRead(path) {
            const file = root.find(path)
            if (file) file.reading = false
            root.note = qsTr("没有下载预览需要的库，因此不能预览。运行 scripts/setup.sh 以后重新构建")
        }
        function closeFile() { if (root.current) root.closeFile(root.current) }
        function step(by) { root.step(by) }
        function find() { Cerdr.call("file.open", root.workspace ? { folder: root.workspace.folder } : {}) }
    }

    Languages {
        id: languages
        panel: root
        page: web
        files: root.files
        current: root.current
    }

    // ---- 界面 ----
    Item {  // 最上面的一行，什么也没有时不占地方
        id: bar
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: back.visible || tabs.visible || check.visible || modes.visible ? 30 : 0
    }
    IconButton {
        id: back
        objectName: "editorBack"
        visible: root.trailAt > 0
        anchors { left: bar.left; leftMargin: 6; verticalCenter: bar.verticalCenter }
        icon: Qt.resolvedUrl("back.svg")
        onClicked: web.tell("travel", -1)
    }
    Tabs {
        id: tabs
        objectName: "editorTabs"
        anchors { left: back.visible ? back.right : parent.left; right: check.left; top: parent.top; leftMargin: 6; rightMargin: 6 }
        files: root.files
        current: root.current
        onChosen: file => {
            file.passing = false
            root.show(file)
        }
        onClosed: file => root.closeFile(file)
    }
    Check {
        id: check
        anchors { right: modes.left; top: parent.top }
        check: root.current ? root.current.check : null
        onNext: {
            web.forceActiveFocus()
            web.tell("nextProblem")
        }
        onExplain: root.explaining = !root.explaining
    }
    Modes {
        id: modes
        objectName: "editorModes"
        anchors { right: parent.right; top: parent.top; rightMargin: 6 }
        file: root.current
        onChosen: reading => root.read(root.current, reading)
    }
    NoticeBar {
        id: notice
        anchors { left: parent.left; right: parent.right; top: bar.bottom }
        readonly property var file: root.current
        readonly property string help: root.explaining && file && file.check ? file.check.help : ""
        readonly property string trouble: file ? file.trouble : ""
        readonly property var ok: ({ text: qsTr("知道了"), action: () => {
            if (root.note !== "") root.note = ""
            else if (trouble !== "") file.trouble = ""
            else root.explaining = false
            root.answered()
        } })
        text: root.asking ? qsTr("“%1”有还没有保存的修改。").arg(root.asking.name)
            : root.files.length > 0 && root.note !== "" ? root.note
            : root.comparing ? qsTr("红色只在别处的内容中，绿色只在你的内容中，可以直接修改。")
            : trouble === "changed" ? qsTr("这个文件在别处改过了，你的修改还没有保存。")
            : trouble === "gone" ? qsTr("这个文件已经不在了。")
            : trouble === "failed" ? file.message
            : help
        choices: root.asking ? [
            { text: qsTr("保存并关闭"), action: () => { const f = root.asking; root.answered(); root.save(f, () => root.drop(f)) } },
            { text: qsTr("不保存"), action: () => { const f = root.asking; root.answered(); root.drop(f) } },
            { text: qsTr("取消"), action: () => root.answered() }
        ] : root.note !== "" ? [ok]
          : root.comparing ? [
            { text: qsTr("保存我的"), action: () => root.overwrite(file) },
            { text: qsTr("使用别处的"), action: () => root.useTheirs(file) },
            { text: qsTr("退出对比"), action: () => root.compared = null }
        ] : trouble === "changed" ? [
            { text: qsTr("查看对比"), action: () => root.compare(file) },
            { text: qsTr("使用别处的"), action: () => root.useTheirs(file) },
            { text: qsTr("用我的覆盖"), action: () => root.overwrite(file) }
        ] : trouble === "gone" ? [
            { text: qsTr("重新建立"), action: () => root.overwrite(file) },
            { text: qsTr("关闭"), action: () => root.closeFile(file) }
        ] : trouble === "" && help !== "" ? [
            { text: qsTr("再试一次"), action: () => { root.explaining = false; languages.again(file); root.answered() } },
            { text: qsTr("知道了"), action: () => { root.explaining = false; root.answered() } }
        ] : [ok]
    }
    WebPage {
        id: web
        objectName: "editorPage"
        page: Qt.resolvedUrl("page.html")
        host: backend
        anchors { left: parent.left; right: parent.right; top: notice.bottom; bottom: request.top }
        visible: root.files.length > 0
        // 有没保存的修改时不释放：内容不会丢，但是不能再撤销
        keep: root.changed.length > 0 || root.call !== ""
        clipboard: true  // 编辑器自己的菜单中的“粘贴”
        onRestarted: {
            root.interrupted()
            root.files.forEach(root.load)
        }
        onBrokenChanged: {
            root.interrupted()
            root.note = qsTr("编辑器的网页多次意外结束，已经不再重新载入。没有保存的修改还在，重新打开窗口后可以继续")
        }
        onFailed: message => {
            if (ready) console.warn("编辑器的网页中出错：" + message)
            else root.note = qsTr("编辑器没有启动：%1").arg(message)
        }
    }
    Text {
        objectName: "editorHint"
        visible: root.files.length === 0 && root.call === ""
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 48)
        readonly property string finding: Cerdr.shortcuts["file.open"] || ""
        text: root.note !== "" ? root.note
            : finding ? qsTr("按 %1 按名称查找文件，或者按住 Ctrl 点击终端里的文件名，就在这里打开它。").arg(finding)
            : qsTr("按住 Ctrl 点击终端里的文件名，就在这里打开它。")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
    Request {
        id: request
        objectName: "editorRequest"
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        file: root.wanted
        onSaveAndFinish: root.save(root.wanted, root.finish)
        onFinish: root.finish()
    }
}
