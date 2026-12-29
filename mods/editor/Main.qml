import QtQuick
import QtWebChannel
import QtWebEngine
import Cerdr

// 编辑文本文件（text.edit）。每个工作区一个，几个文件排成标签页。网页（page.html）中是 VS Code 使用的编辑器
// Monaco，只负责显示和修改；读写文件、标签页和提示都在这里。
Panel {
    id: root
    objectName: "editor"

    property var files: []        // 打开的文件，见 fileType
    property var current: null    // 正在显示的
    property var asking: null     // 有没保存的修改，正在问要不要关闭的
    property string note: ""      // 与正在显示的文件无关的说明，例如打不开
    property bool ready: false    // 网页可以使用了
    property var waiting: []      // 等网页可以使用以后再交给它的
    property int crashes: 0
    property int handled: 0       // 处理过的 requests
    property bool saved: false    // 这次调用中保存过
    property string finished: ""  // 已经报告完成的调用
    property var compared: null   // 正在与别处改过的内容对比的文件
    property int releaseAfter: 5 * 60 * 1000  // 看不见这么多毫秒以后，释放网页占用的内存
    property var asleep: []       // 释放时打开着的文件，再看见时重新载入

    // agent 在等用户改完的那个文件
    readonly property var wanted: call !== "" && call !== finished ? find(input.file) : null
    readonly property var changed: files.filter(f => f.dirty)
    readonly property bool comparing: compared !== null

    title: current ? (current.dirty ? "● " : "") + shortName(current.path) + (current.readOnly ? qsTr("（只读）") : "") : ""
    focusItem: asking ? notice : web
    dirty: changed.length > 0
    dirtyReason: changed.length === 1 ? qsTr("“%1”有还没有保存的修改").arg(changed[0].name)
                                      : qsTr("%1 个文件有还没有保存的修改").arg(changed.length)
    keepOpen: files.some(f => f.mine || f.dirty)
    watchedFiles: files.map(f => f.path)
    onFileChanged: path => {
        const file = find(path)
        if (file) refresh(file, 0)
    }
    onComparingChanged: if (!comparing) tell("endCompare")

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
            property bool mine: true     // 用户自己打开的，不只是 agent 请用户改的
            property bool readOnly: false
            property bool dirty: unsaved !== null
            property bool saving: false
            property var then: null      // 保存成功以后做什么
            property string trouble: ""  // changed（在别处改过）、gone（已经删除）或 failed
            property string message: ""
            property string theirs: ""   // 别处改过以后的版本，已经不在时为空
            onTroubleChanged: if (trouble !== "changed" && root.compared === file) root.compared = null
        }
    }

    // ---- 打开 ----
    function follow() {
        handled = requests
        saved = false
        if (input.file) open(input.file, input.line || 0)
        Qt.callLater(remember)
    }
    function find(path) { return files.find(f => f.path === path) || null }
    function open(path, line) {
        const asked = call, known = find(path)
        if (known) {
            if (asked === "") known.mine = true
            show(known, line)
            return refresh(known, line)
        }
        readFile(path, r => {
            if (find(path)) return open(path, line)
            if (r.error !== "") {
                if (asked !== "" && asked === call) return fail(r.error)
                note = r.error
                return
            }
            const file = fileType.createObject(root, { path, version: r.version, mine: asked === "", readOnly: !r.writable })
            files = files.concat(file)
            tell("open", path, r.text, null, file.readOnly, null)
            show(file, line)
        })
    }
    function show(file, line) {
        note = ""
        asking = null
        compared = null
        current = file
        if (line > 0 && !ready) file.at = { line }  // 网页载入以后，打开时转到这里
        tell("show", file.path, line || 0)
        Qt.callLater(remember)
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
            tell("open", file.path, r.text || "", file.unsaved, file.readOnly, file.at)
            if (file === current) tell("show", file.path, 0)
        })
    }
    // 可能在别处改过。没有自己的修改时换成新的内容，否则由用户决定
    function refresh(file, line) {
        readFile(file.path, r => {
            if (!files.includes(file) || file.saving) return
            if (r.code === "no_file") {
                file.trouble = "gone"
                file.theirs = ""
            } else if (r.error !== "") return
            else if (r.version === file.version) {  // 没有变，或者又改回来了
                if (file.trouble !== "failed") file.trouble = ""
            } else take(file, r, file.dirty && r.text !== file.unsaved, line)
        })
    }
    // keep：不能换掉用户的修改。用户可能正在输入，这里还不知道，因此最后由网页判断（host.taken 或 conflict）
    function take(file, r, keep, line) {
        if (keep) return conflict(file, r.version, r.text)
        tell("replace", file.path, r.text, r.version, r.text === file.unsaved)
        if (line > 0) tell("show", file.path, line)
    }
    function conflict(file, version, text) {
        file.trouble = "changed"
        file.theirs = version
        if (file === compared) tell("compare", file.path, text)
    }

    // ---- 保存 ----
    // 内容在网页中，先请它交过来（host.save）。保存成功后调用 then
    function save(file, then) {
        if (file.saving) return
        file.saving = true
        file.then = then || null
        tell("save", file.path)
    }
    function write(file, text, id) {
        writeFile({ path: file.path, text, version: file.version }, r => {
            file.saving = false
            if (r.error !== "") {
                file.trouble = r.code === "changed" || r.code === "gone" ? r.code : "failed"
                file.message = r.error
                if (file.trouble !== "failed") refresh(file, 0)
                return
            }
            file.version = r.version
            file.trouble = ""
            if (file === wanted) saved = true
            tell("saved", file.path, id)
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
            } else tell("replace", file.path, r.text, r.version, true)
        })
    }
    // 在同一处显示两份内容的不同
    function compare(file) {
        readFile(file.path, r => {
            if (file !== current || file.trouble !== "changed" || r.error !== "") return
            compared = file
            conflict(file, r.version, r.text)
            if (activeFocus) web.forceActiveFocus()
        })
    }

    // ---- 释放内存 ----
    // 有没保存的修改时不释放：内容不会丢，但是不能再撤销
    Timer {
        interval: root.releaseAfter
        running: !root.visible && root.ready && root.changed.length === 0 && root.call === ""
        onTriggered: {
            root.ready = false
            root.compared = null
            root.asleep = root.files
            web.lifecycleState = WebEngineView.LifecycleState.Discarded
        }
    }
    onVisibleChanged: {
        if (!visible || asleep.length === 0) return
        const before = asleep.filter(f => files.includes(f))
        asleep = []
        web.lifecycleState = WebEngineView.LifecycleState.Active  // 重新载入网页
        before.forEach(load)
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
        tell("close", file.path)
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
    function tell(what, ...values) {
        const code = "page." + what + "(" + values.map(v => JSON.stringify(v)).join(",") + ")"
        if (ready) web.runJavaScript(code)
        else waiting.push(code)
    }
    function remember() {
        savedState = {
            handled, saved, current: current ? current.path : "",
            files: files.map(f => ({ path: f.path, version: f.version, unsaved: f.unsaved, at: f.at, mine: f.mine }))
        }
    }

    // 网页中的部分告诉这里发生了什么，见 page.js
    QtObject {
        id: host
        WebChannel.id: "host"
        function look() { return root.look }
        function ready() {
            root.ready = true
            root.waiting.forEach(code => web.runJavaScript(code))
            root.waiting = []
        }
        function failed(message) {
            if (root.ready) console.warn("编辑器的网页中出错：" + message)
            else root.note = qsTr("编辑器没有启动：%1").arg(message)
        }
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
        function placeChanged(path, line, column, top) {
            const file = root.find(path)
            if (file) file.at = { line, column, top }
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
        function closeFile() { if (root.current) root.closeFile(root.current) }
        function step(by) { root.step(by) }
        function find() { Cerdr.call("file.open", root.workspace ? { folder: root.workspace.folder } : {}) }
    }

    readonly property string font: '"' + Cerdr.theme.terminalFont + '", monospace'
    readonly property real fontSize: measure.fontInfo.pixelSize
    // 网页中使用的样式，见 page.js
    readonly property string look: {
        const t = Cerdr.theme, color = c => String(Qt.rgba(c.r, c.g, c.b, 1))  // 总是不透明，否则代码看不清
        return JSON.stringify({
            font: font, size: fontSize, dark: t.dark,
            colors: {
                "editor.background": color(t.background), "editor.foreground": color(t.text),
                "editorGutter.background": color(t.background), "editorWidget.background": color(t.popup),
                "editorWidget.border": color(t.border), "menu.background": color(t.popup), "focusBorder": color(t.accent)
            }
        })
    }
    onLookChanged: tell("style", look)
    Text {  // 把“点”换算成像素
        id: measure
        visible: false
        font { family: Cerdr.theme.terminalFont; pointSize: Cerdr.theme.terminalFontSize }
    }

    // ---- 界面 ----
    Tabs {
        id: tabs
        objectName: "editorTabs"
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 6 }
        files: root.files
        current: root.current
        onChosen: file => root.show(file)
        onClosed: file => root.closeFile(file)
    }
    Notice {
        id: notice
        anchors { left: parent.left; right: parent.right; top: tabs.bottom }
        readonly property var file: root.current
        readonly property string trouble: file ? file.trouble : ""
        readonly property var ok: ({ text: qsTr("知道了"), action: () => {
            if (root.note !== "") root.note = ""
            else file.trouble = ""
            root.answered()
        } })
        text: root.asking ? qsTr("“%1”有还没有保存的修改。").arg(root.asking.name)
            : root.files.length > 0 && root.note !== "" ? root.note
            : root.comparing ? qsTr("红色只在别处的内容中，绿色只在你的内容中，可以直接修改。")
            : trouble === "changed" ? qsTr("这个文件在别处改过了，你的修改还没有保存。")
            : trouble === "gone" ? qsTr("这个文件已经不在了。")
            : trouble === "failed" ? file.message : ""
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
        ] : [ok]
    }
    WebEngineView {
        id: web
        objectName: "editorPage"
        readonly property url page: Qt.resolvedUrl("page.html")
        property bool started: false
        anchors { left: parent.left; right: parent.right; top: notice.bottom; bottom: request.top }
        visible: root.files.length > 0
        backgroundColor: Qt.alpha(Cerdr.theme.background, 1)
        // 有文件时才启动，它要占用不少内存
        url: started ? page : ""
        webChannel: WebChannel { registeredObjects: [host] }
        settings.javascriptCanAccessClipboard: true  // 编辑器自己的菜单中的“粘贴”
        settings.javascriptCanPaste: true
        settings.focusOnNavigationEnabled: false
        onVisibleChanged: if (visible) started = true
        Component.onCompleted: if (visible) started = true
        // 只显示这一个网页。拖进来的文件不能代替它，其中的网址交给 cerdr 打开
        onNavigationRequested: r => { if (String(r.url) !== String(page)) r.reject() }
        onNewWindowRequested: r => Cerdr.trigger("click.url", { url: String(r.requestedUrl) })
        onContextMenuRequested: r => r.accepted = true  // 编辑器有自己的菜单
        onRenderProcessTerminated: {
            root.ready = false
            root.waiting = []
            root.compared = null
            root.files.forEach(f => { f.saving = false; f.then = null })
            if (++root.crashes > 3) return root.note = qsTr("编辑器的网页多次意外结束，已经不再重新载入。没有保存的修改还在，重新打开窗口后可以继续")
            Qt.callLater(() => {
                reload()
                root.files.forEach(root.load)
            })
        }
    }
    Text {
        objectName: "editorHint"
        visible: root.files.length === 0 && root.call === ""
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 48)
        readonly property string keys: Cerdr.shortcuts["file.open"] || ""
        text: root.note !== "" ? root.note
            : (keys ? qsTr("按 %1 按名称查找文件，或者").arg(keys) : "") + qsTr("按住 Ctrl 点击终端里的文件名，就在这里打开它。")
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
