import QtQuick
import Cerdr
import Cerdr.Shell

// 窗口框架：摆放面板，分配键盘焦点，执行 cerdr 自己的操作，显示提示。看得见的其余部分都是 mod。
Window {
    id: win
    width: 1200
    height: 720
    visible: true
    color: Cerdr.theme.background
    title: (Cerdr.workspaces.current ? Cerdr.workspaces.current.label : "cerdr") + (Shell.safe ? qsTr("（安全模式）") : "")

    property bool safe: false
    property string folder: ""         // 启动时所在的目录
    property string problem: ""
    // 等待用户确认的事。asking 是有关的工作区或面板，它自行结束时自动变为空，不再询问
    property QtObject asking: null
    property string question: ""
    property var agreed: null          // 用户同意后执行

    // ---- 打开和关闭 ----

    // cerdr 自己提供的功能，说明见 functions 目录
    function operate(name, input) {
        if (name === "panel.close") return closeActive()
        closeOverlay()
        switch (name) {
        case "workspace.create": return Cerdr.workspaces.create(input)
        case "workspace.next": return Cerdr.workspaces.selectNext(1)
        case "workspace.previous": return Cerdr.workspaces.selectNext(-1)
        case "workspace.waiting": return Cerdr.workspaces.selectWaiting()
        case "panel.maximize": return maximize()
        }
        problem = qsTr("这个版本的窗口不能执行 %1").arg(name)
    }
    // 有新的功能可以给 agent 使用时询问用户，不与其它临时界面同时出现
    function askAboutGuide() {
        if (!Cerdr.guide.wanted || !Cerdr.workspaces.current || Shell.overlays.count > 0) return
        Cerdr.guide.markShown()
        Cerdr.call("agent.guide")
    }
    function openNew() { Cerdr.call("workspace.new", { folder: folder }) }
    function closeOverlay() {
        if (Shell.overlays.count > 0) Shell.closePanel(Shell.overlays.items[0])
    }
    function viewOf(workspace) {
        for (let i = 0; i < views.count; ++i)
            if (views.itemAt(i) && views.itemAt(i).workspace === workspace) return views.itemAt(i)
        return null
    }
    // 正在工作或等待用户的 agent、有未提交内容的面板，关闭前先确认
    function unfinished(host) {
        const terminal = Cerdr.terminals.find(host.info.input.term || "")
        return (terminal && ["working", "blocked"].includes(terminal.state)) || (host.panel && host.panel.dirty)
    }
    function closeWorkspace(workspace) {
        if (viewOf(workspace).hosts().some(unfinished)) askToClose(workspace, workspace.label, () => Shell.closeWorkspace(workspace))
        else Shell.closeWorkspace(workspace)
    }
    function closeActive() {
        const workspace = Cerdr.workspaces.current
        if (!workspace) return
        if (Shell.overlays.count > 0) return closeOverlay()
        const host = viewOf(workspace).activeHost()
        if (host) closePanel(host.info)
        else closeWorkspace(workspace)
    }
    function closePanel(info) {
        const host = viewOf(info.workspace).hosts().find(h => h.info === info)
        if (info.workspace.panels.count === 1) closeWorkspace(info.workspace)
        else if (host && unfinished(host)) askToClose(info, info.title, () => Shell.closePanel(info))
        else Shell.closePanel(info)
    }
    function maximize() {
        const host = Cerdr.workspaces.current ? viewOf(Cerdr.workspaces.current).activeHost() : null
        if (host) host.info.maximized = !host.info.maximized
    }
    function switchMod(info, mod) {
        const host = viewOf(info.workspace).hosts().find(h => h.info === info)
        const use = () => Shell.usePanel(info, mod)
        if (info.mod === mod || !host || !host.panel || !host.panel.dirty) use()
        else ask(info, qsTr("“%1”里还没有提交的内容不会带过去。回车切换，Esc 取消").arg(short(info.title)), use)
    }
    // 用户打开的面板需要键盘时，直接可以输入
    function useOpened(id) {
        const view = viewOf(Cerdr.workspaces.current)
        const host = view && view.hosts().find(h => h.info.id === id)
        if (host) host.info.reveal()
        if (host && host.panel && host.panel.focusItem) view.used = host
        Qt.callLater(giveFocus)
    }
    function short(title) { return title.slice(0, 30) }
    function ask(about, text, action) {
        question = text
        agreed = action
        asking = about
    }
    function askToClose(about, title, action) {
        ask(about, qsTr("“%1”还没有结束。回车关闭，Esc 取消").arg(short(title)), action)
    }
    function agree() {
        asking = null
        agreed()
    }

    // ---- 键盘焦点 ----
    // 依次给：请用户确认的提示、盖在上面的面板、当前工作区里最近使用的面板。
    // 不需要键盘的面板（例如列表）被点击后，焦点仍回到原处；其中的输入框可以自己取得焦点。

    function hostOf(item) {
        while (item && !(item instanceof PanelHost)) item = item.parent
        return item
    }
    function giveFocus() {
        const view = viewOf(Cerdr.workspaces.current), overlay = overlays.itemAt(0)
        const host = overlay ? overlay.host : view ? view.activeHost() : null
        if (asking) confirm.forceActiveFocus()
        else if (host) host.takeFocus()
    }
    function checkFocus() {
        if (!active || activeFocusItem === confirm) return
        const host = hostOf(activeFocusItem)
        const inside = host && activeFocusItem.visible && activeFocusItem !== host && activeFocusItem !== host.panel
        if (!inside) return giveFocus()
        asking = null
        const view = host.info && viewOf(host.info.workspace)
        if (view && view.hosts().includes(host)) view.used = host
    }
    onActiveFocusItemChanged: Qt.callLater(checkFocus)
    Connections {  // 隐藏的元素仍会保留焦点，例如改名用的输入框
        target: win.activeFocusItem
        function onVisibleChanged() { Qt.callLater(win.checkFocus) }
    }
    onActiveChanged: Qt.callLater(checkFocus)
    // 立即拿到焦点：之前排队的 checkFocus 看到焦点还在别处，会以为用户已经转去做别的，取消询问
    onAskingChanged: {
        if (asking) confirm.forceActiveFocus()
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
        function onNotified(message) { win.problem = message }
        function onOperationRequested(name, input) { win.operate(name, input) }
        function onPanelOpened(id) { win.useOpened(id) }
        function onPanelCloseRequested(info) { win.closePanel(info) }
        function onModSwitchRequested(info, mod) { win.switchMod(info, mod) }
    }
    Connections {
        target: Shell
        property string shown: ""
        function onCatalogChanged() {
            const n = Shell.problems.length
            const now = n === 0 ? "" : Shell.problems[0] + (n > 1 ? qsTr("（另有 %1 个问题）").arg(n - 1) : "")
            if (now || win.problem === shown) win.problem = now  // 文件改好后不再提示
            shown = now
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
            win.problem = ""
            win.asking = null
            win.closeOverlay()
            if (!Cerdr.workspaces.current && Cerdr.workspaces.ready) win.openNew()
            Qt.callLater(win.giveFocus)
            Qt.callLater(win.askAboutGuide)
        }
        function onCloseRequested(workspace) { win.closeWorkspace(workspace) }
    }
    Connections {
        target: Shell.overlays
        function onCountChanged() {
            Qt.callLater(win.giveFocus)
            Qt.callLater(win.askAboutGuide)
        }
    }
    Connections {
        target: Cerdr.guide
        function onChanged() { Qt.callLater(win.askAboutGuide) }
    }

    // ---- 界面 ----

    PanelArea {
        anchors.fill: parent
        model: Shell.panels
        tree: Shell.tree

        // 只用来计算新终端的尺寸
        TerminalView {
            id: probe
            visible: false
            anchors { fill: parent; margins: 6 }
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
                anchors.fill: parent
                color: "transparent"  // 是否遮住后面的内容由 mod 决定
            }
        }

        Rectangle {
            objectName: "notice"
            readonly property string message:
                Shell.error
                || (!Shell.connected && Cerdr.workspaces.count ? qsTr("与后台程序的连接已断开，按回车重新连接") : "")
                || (win.asking ? win.question : "")
                || win.problem
            visible: message !== ""
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 32
            color: win.asking ? Cerdr.theme.warningBackground : Cerdr.theme.noticeBackground
            Text {
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 24)
                elide: Text.ElideRight
                text: parent.message
                textFormat: Text.PlainText
                color: Cerdr.theme.text
                font.pixelSize: Cerdr.theme.fontSize
            }
            TapHandler { onTapped: win.problem = "" }
        }
        // 请用户确认时接收键盘输入
        Item {
            id: confirm
            Keys.onPressed: e => {
                e.accepted = true
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) win.agree()
                if (e.key === Qt.Key_Escape) win.asking = null
            }
        }
    }

    Instantiator {
        model: Shell.shortcuts
        Shortcut {
            required property var modelData
            sequence: modelData.keys
            onActivated: Shell.press(modelData.index)
        }
    }
    Shortcut { enabled: !Shell.connected; sequence: "Return"; onActivated: Shell.open(win.safe, win.folder) }
}
