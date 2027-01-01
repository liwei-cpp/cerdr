import QtQuick
import Cerdr
import Cerdr.Shell

// 窗口框架：摆放面板，分配键盘焦点，执行 cerdr 自己的操作，显示提示。看得见的其余部分都是 mod。
Window {
    id: win
    width: 1200
    height: 720
    visible: true
    // 面板没有盖满时才用另外的底色，否则打开窗口时会先闪过它
    readonly property bool covered: Cerdr.theme.gap === 0 && Cerdr.theme.radius === 0 && Cerdr.theme.background.a === 1
    color: covered ? Cerdr.theme.background : Cerdr.theme.canvas
    title: (Cerdr.workspaces.current ? Cerdr.workspaces.current.fullLabel : "cerdr") + (Shell.safe ? qsTr("（安全模式）") : "")

    property bool safe: false
    property string folder: ""         // 启动时所在的目录
    property string problem: ""
    property double problemAt: 0  // 什么时候出现的
    onProblemChanged: problemAt = Date.now()
    property alias asking: question.about  // 正在请用户确认的工作区或面板

    // ---- 打开和关闭 ----

    // cerdr 自己提供的功能，说明见 functions 目录
    function operate(name, input) {
        if (name === "panel.close") return closeActive()
        if (name === "edit.accept") return acceptEdit()
        if (!name.startsWith("layout.")) closeOverlay()  // 从设置里换 layout、恢复摆放以后，设置还开着
        switch (name) {
        case "workspace.create": return Cerdr.workspaces.create(input)
        case "workspace.next": return Cerdr.workspaces.selectNext(1)
        case "workspace.previous": return Cerdr.workspaces.selectNext(-1)
        case "workspace.waiting": return Cerdr.workspaces.selectWaiting()
        case "panel.maximize": return maximize()
        case "layout.restore": return Shell.restoreLayout()
        case "layout.use": return Shell.useLayout(input.name || "", error => {
            if (error) win.problem = error
            else if (Shell.safe) win.problem = qsTr("已经写进设置，正常打开时生效")
        })
        case "layout.set": return Shell.setLayoutOption(input.name || "", input.value, error => { if (error) win.problem = error })
        case "layout.reset": return Shell.resetLayoutOptions(error => { if (error) win.problem = error })
        case "layout.fold":
            if (Cerdr.layout.foldSide) Shell.fold(!Cerdr.layout.folded)
            else problem = qsTr("这个 layout 的列表不在单独的一列，不能收起")
            return
        case "layout.install": return missing.open(input.name || "")
        case "package.manage": return packages.open()
        case "layout.save": return Shell.saveLayout(input.name || "", error => {
            win.problem = error || qsTr("已保存为“%1”，并改用它").arg(input.name)
        })
        }
        problem = qsTr("这个版本的窗口不能执行 %1").arg(name)
    }
    // 有新的功能可以给 agent 使用时询问用户，不与其它临时界面同时出现
    property bool introducing: false  // 已经要求显示，对话框还没有出现
    function askAboutGuide() {
        if (!Cerdr.workspaces.current || Shell.overlays.count > 0 || introducing) return
        const about = Cerdr.guide.wanted ? "functions" : Cerdr.confirm.wanted ? "confirm" : ""
        if (!about) return
        introducing = true
        if (about === "confirm") Cerdr.confirm.markShown()
        else Cerdr.guide.markShown()
        Cerdr.call("agent.guide", { about: about })  // 关闭以后再问下一件
    }
    function openNew() { Cerdr.call("workspace.new", { folder: folder }) }
    function closeOverlay() {
        while (Shell.overlays.count > 0) Shell.closePanel(Shell.overlays.items[0])
    }
    function viewOf(workspace) {
        for (let i = 0; i < views.count; ++i)
            if (views.itemAt(i) && views.itemAt(i).workspace === workspace) return views.itemAt(i)
        return null
    }
    // 关闭会不会丢失内容，由 mod 用 dirty 说明，这里不区分是哪种 mod
    function dirty(host) { return !!host && !!host.panel && host.panel.dirty }
    function reasonOf(host) { return host.panel.dirtyReason || qsTr("有还没有保存的内容") }
    property QtObject closing: null  // 准备关闭的工作区，正在查看它用过的 worktree
    function closeWorkspace(workspace) {
        if (closing === workspace) return
        const id = workspace.id
        closing = workspace
        Shell.worktreesOf(workspace, worktrees => {
            if (!closing || closing.id !== id) return  // 已经结束，或者用户取消了
            const asked = question.about === closing
            // 只有用户自己建的，或者都还有别人在用，就不必询问
            const ask = worktrees.some(t => t.removable && t.by) ? worktrees : []
            if (asked && ask.length > 0) question.worktrees = ask
            else if (asked && question.reasons.length === 0) question.agree()
            else if (asked) question.worktrees = []
            else askToCloseWorkspace(closing, ask)
            closing = null
        })
        if (closing) slow.restart()
    }
    Timer {  // 等得久了，先显示对话框
        id: slow
        interval: 300
        onTriggered: if (win.closing) win.askToCloseWorkspace(win.closing, null)
    }
    function askToCloseWorkspace(workspace, worktrees) {
        const view = viewOf(workspace), all = view.hosts()
        askToClose(workspace, workspace.fullLabel, view, all.filter(dirty).map(
            h => all.length > 1 ? qsTr("%1：%2").arg(short(h.info.title)).arg(reasonOf(h)) : reasonOf(h)),
            chosen => Shell.closeWorkspace(workspace, chosen), worktrees)
    }
    function closeActive() {
        const workspace = Cerdr.workspaces.current
        if (!workspace) return
        if (question.about && question.closing) return question.agree()
        if (Shell.overlays.count > 0) return closeOverlay()
        const host = viewOf(workspace).activeHost()
        if (host) closePanel(host.info)
        else closeWorkspace(workspace)
    }
    function closePanel(info) {
        const host = viewOf(info.workspace).hosts().find(h => h.info === info)
        if (dirty(host)) info.reveal()  // 让用户看到要关闭的是什么
        if (info.workspace.panels.count === 1) closeWorkspace(info.workspace)
        else askToClose(info, info.title, host, dirty(host) ? [reasonOf(host)] : [], () => Shell.closePanel(info))
    }
    // 没有会丢失的内容时直接关闭
    function askToClose(about, title, over, reasons, action, worktrees = []) {
        if (reasons.length === 0 && worktrees && worktrees.length === 0) return action([])
        question.ask({ about: about, over: over, title: qsTr("关闭“%1”？").arg(short(title)), reasons: reasons,
                       agree: qsTr("关闭"), closing: true, action: action, worktrees: worktrees })
    }
    // 同意 agent 准备写入的修改。要让用户先看到改了什么，因此看不见或者刚刚出现时不算
    function acceptEdit() {
        if (asking || Shell.overlays.count > 0) return
        const view = viewOf(Cerdr.workspaces.current)
        const host = view && view.hosts().find(h => h.info.confirms && h.info.asks)
        if (!host || !host.panel) Cerdr.notify(qsTr("没有等你确认的文件修改"))
        else if (host.info.hidden) host.info.reveal()
        else if (!host.info.justAsked()) host.panel.agreed()
    }
    function maximize() {
        const host = Cerdr.workspaces.current ? viewOf(Cerdr.workspaces.current).activeHost() : null
        if (host) host.info.maximized = !host.info.maximized
    }
    function switchMod(info, mod) {
        const host = viewOf(info.workspace).hosts().find(h => h.info === info)
        const use = () => Shell.usePanel(info, mod)
        if (info.mod === mod || !dirty(host)) return use()
        question.ask({ about: info, over: host, title: qsTr("离开“%1”？").arg(short(info.title)), reasons: [reasonOf(host)],
                       note: qsTr("这些内容不会带过去，换回来时还在。"), agree: qsTr("切换"), action: use })
    }
    // 用户打开的面板需要键盘时，直接可以输入
    function useOpened(id) {
        const view = viewOf(Cerdr.workspaces.current)
        const host = view && view.hosts().find(h => h.info.id === id)
        if (host) host.info.reveal()
        if (host && host.panel && host.panel.focusItem) view.use(host)
        giveFocus()  // 立即给它：之前排队的 checkFocus 看到键盘还在别处，会以为用户又回到了那里
        Qt.callLater(giveFocus)
    }
    // 面板中已经说明了这个原因，底部不再重复
    function explained(text) {
        const view = viewOf(Cerdr.workspaces.current)
        return !!view && view.hosts().some(h => !h.panel && !h.info.hidden && h.problem === text)
    }
    function short(title) { return title.slice(0, 30) }

    // ---- 键盘焦点 ----
    // 依次给：重新连接的对话框、安装 mod 的对话框、请用户确认的提示、盖在上面的面板、当前工作区里最近使用的面板。
    // 不需要键盘的面板（例如列表）被点击后，焦点仍回到原处；其中的输入框可以自己取得焦点。

    function hostOf(item) {
        while (item && !(item instanceof PanelHost)) item = item instanceof Outside ? item.home : item.parent
        return item
    }
    function giveFocus() {
        const view = viewOf(Cerdr.workspaces.current), overlay = overlays.itemAt(overlays.count - 1)
        const host = overlay ? overlay.host : view ? view.activeHost() : null
        if (disconnected.shown) disconnected.forceActiveFocus()
        else if (missing.shown) missing.forceActiveFocus()
        else if (packages.shown) packages.takeFocus()
        else if (asking) question.forceActiveFocus()
        else if (host) host.takeFocus()
    }
    function checkFocus() {
        if (!active) return
        if (disconnected.shown || missing.shown) return giveFocus()
        if (activeFocusItem === question || packages.shown && packages.activeFocus) return
        const host = hostOf(activeFocusItem)
        const inside = host && activeFocusItem.visible && activeFocusItem !== host && activeFocusItem !== host.panel
        if (!inside) return giveFocus()
        asking = null
        const view = host.info && viewOf(host.info.workspace)
        if (view && view.hosts().includes(host)) view.use(host)
    }
    // 键盘给鼠标所在的面板。只在鼠标从一个面板移到另一个时才换，面板自己打开或者移动到鼠标下面不算
    PointerWatch {
        window: Cerdr.settings.focus === "hover" ? win : null
        onMoved: (from, to) => win.followMouse(from, to)
    }
    function followMouse(from, to) {
        const view = viewOf(Cerdr.workspaces.current)
        if (!active || !view || asking || disconnected.shown || missing.shown || packages.shown || Shell.overlays.count > 0) return
        const now = hostOf(activeFocusItem), next = view.hostAt(to)
        if (now && !view.hosts().includes(now)) return  // 正在列表里改名
        if (!next || next === now || next === view.hostAt(from) || !next.panel || !next.panel.focusItem) return
        view.use(next)
        giveFocus()
    }
    onActiveFocusItemChanged: Qt.callLater(checkFocus)
    Connections {  // 隐藏的元素仍会保留焦点，例如改名用的输入框
        target: win.activeFocusItem
        function onVisibleChanged() { Qt.callLater(win.checkFocus) }
    }
    onActiveChanged: Qt.callLater(checkFocus)
    // 立即拿到焦点：之前排队的 checkFocus 看到焦点还在别处，会以为用户已经转去做别的，取消询问
    onAskingChanged: {
        if (!asking) closing = null
        if (asking) question.forceActiveFocus()
        else Qt.callLater(giveFocus)
    }

    // ---- 与后台程序的联系 ----

    Component.onCompleted: Shell.open(safe, folder)

    Binding {
        target: Cerdr.terminals
        property: "newSize"
        value: probe.size
    }
    Binding {
        target: Shell
        property: "activePanel"
        value: {
            const view = win.viewOf(Cerdr.workspaces.current)
            return view && view.used ? view.used.info : null
        }
    }
    Connections {
        target: Cerdr
        function onNotified(message) {
            win.problem = message
            win.problemAt = Date.now()  // 与正在显示的相同时也算
        }
        function onOperationRequested(name, input) { win.operate(name, input) }
        function onPanelOpened(id) { win.useOpened(id) }
    }
    Connections {
        target: Shell
        property string shown: ""
        function onConnectedChanged() {  // 没有做完的操作都失败了，不用一一说明
            win.problem = ""
            win.asking = null
        }
        function onCatalogChanged() {
            const n = Shell.problems.length
            const now = n === 0 ? "" : Shell.problems[0] + (n > 1 ? qsTr("（另有 %1 个问题）").arg(n - 1) : "")
            if (now || win.problem === shown) win.problem = now  // 文件改好后不再提示
            shown = now
            if (Shell.asks && !missing.shown && !packages.shown) missing.open(Cerdr.layout.id)
        }
    }
    Connections {
        target: Cerdr.workspaces
        function onReadyChanged() {
            if (!Cerdr.workspaces.ready) return
            if (Cerdr.workspaces.count === 0) win.openNew()
            Qt.callLater(win.giveFocus)
        }
        function onCurrentChanged() {
            // 刚出现的留着，用户还没有看到，例如打开窗口时说明停用了哪个 mod
            if (Date.now() - win.problemAt > 2000) win.problem = ""
            win.asking = null
            win.closeOverlay()
            if (!Cerdr.workspaces.current && Cerdr.workspaces.ready) win.openNew()
            Qt.callLater(win.giveFocus)
            Qt.callLater(win.askAboutGuide)
        }
        function onCloseRequested(workspace) { win.closeWorkspace(workspace) }
        function onPanelWanted(info) { win.useOpened(info.id) }
        function onPanelCloseRequested(info) { win.closePanel(info) }
        function onModSwitchRequested(info, mod) { win.switchMod(info, mod) }
    }
    Connections {
        target: Shell.overlays
        function onCountChanged() {
            win.introducing = false
            Qt.callLater(win.giveFocus)
            Qt.callLater(win.askAboutGuide)
        }
    }
    Connections {
        target: Cerdr.guide
        function onChanged() { Qt.callLater(win.askAboutGuide) }
    }
    Connections {
        target: Cerdr.confirm
        function onChanged() { Qt.callLater(win.askAboutGuide) }
    }

    // ---- 界面 ----

    PanelArea {
        id: frame
        anchors.fill: parent
        model: Shell.panels
        tree: Shell.tree
        adjustable: true
        margin: Cerdr.theme.gap
        image: Shell.images.window || null
        onResized: (path, sizes) => Shell.resize(null, path, sizes, () => frame.resizing = null)

        // 只用来计算新终端的尺寸
        TerminalView {
            id: probe
            visible: false
            anchors { fill: parent; margins: 6 }
        }
        Rectangle {  // 一个工作区也没有时，后面的颜色和图片与有工作区时相同
            objectName: "noWorkspace"
            anchors.fill: parent
            visible: Cerdr.workspaces.count === 0
            color: Shell.images.window?.path ? "transparent" : Cerdr.theme.background
            Backdrop {
                anchors.fill: parent
                what: Shell.images.workspace || null
            }
        }
        Repeater {
            id: views
            model: Cerdr.workspaces
            WorkspaceView {
                anchors.fill: parent
                onMaximizedChanged: Qt.callLater(win.giveFocus)
            }
        }
        Repeater {
            id: overlays
            model: Shell.overlays
            PanelSlot {
                required property int index
                anchors.fill: parent
                visible: index === overlays.count - 1
                bare: true  // 是否遮住后面的内容由 mod 决定
            }
        }

        Rectangle {
            objectName: "notice"
            visible: !disconnected.shown && win.problem !== "" && !win.explained(win.problem)
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 32
            color: Cerdr.theme.noticeBackground
            Text {
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 24)
                elide: Text.ElideRight
                text: win.problem
                textFormat: Text.PlainText
                color: Cerdr.theme.text
                font.pixelSize: Cerdr.theme.fontSize
            }
            MouseArea {  // 不用 TapHandler：点击和滚动不能落到被盖住的面板上，那里可能是“同意”
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: win.problem = ""
                onWheel: {}
            }
        }
    }
    Question {
        id: question
        anchors.fill: parent
    }
    Packages {
        id: packages
        anchors.fill: parent
        onShownChanged: Qt.callLater(win.giveFocus)
        onFinished: message => win.problem = message
        onIncomplete: layout => missing.open(layout)
    }
    MissingMods {
        id: missing
        anchors.fill: parent
        onShownChanged: Qt.callLater(win.giveFocus)
        onFinished: message => win.problem = message
    }
    Disconnected {
        id: disconnected
        anchors.fill: parent
        onShownChanged: {
            if (shown) win.giveFocus()  // 立即拿到，否则这时按下的键还会送到旧画面里
            Qt.callLater(win.giveFocus)
        }
        onReconnect: Shell.open(win.safe, win.folder)
    }

    Instantiator {
        model: Shell.shortcuts
        Shortcut {
            required property var modelData
            enabled: !disconnected.shown && !missing.shown && !packages.shown
            sequence: modelData.keys
            autoRepeat: false  // 按住关闭的快捷键时，不能连询问也一起同意了
            onActivated: Shell.press(modelData.index)
        }
    }
}
