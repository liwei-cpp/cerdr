import QtQuick
import Cerdr
import Cerdr.Shell

// 窗口框架：摆放各部分，分配键盘焦点，处理快捷键，显示提示。
Window {
    id: win
    width: 1200
    height: 720
    visible: true
    color: Cerdr.theme.background
    title: Cerdr.terminals.current ? Cerdr.terminals.current.label : "cerdr"

    property var settings: ({})
    property string cwd: ""
    property string problem: ""
    property bool creating: false        // 正在选择要新建的 agent
    property Terminal closing: null      // 等待用户确认关闭的终端；它自行结束时自动变为空
    // 键盘输入暂时不归终端
    readonly property bool busy: newAgent.visible || closing || agentList.editing

    function folder() {
        const t = Cerdr.terminals.current
        return (t && t.cwd) || cwd
    }
    function openNew() {
        newAgent.open(folder())
        creating = true
    }
    // 正在工作或等待用户的 agent，关闭前先确认
    function close(terminal) {
        if (!terminal) return
        if (["working", "blocked"].includes(terminal.state)) closing = terminal
        else Cerdr.terminals.close(terminal)
    }

    Component.onCompleted: {
        if (settings.fontFamily) Cerdr.theme.terminalFont = settings.fontFamily
        if (settings.fontSize) Cerdr.theme.terminalFontSize = settings.fontSize
        Shell.open()
    }

    Binding {
        target: Cerdr.terminals
        property: "newSize"
        value: probe.size
    }
    Connections {
        target: Cerdr.terminals
        function onReadyChanged() {
            win.problem = ""
            if (Cerdr.terminals.count === 0) newAgent.open(win.cwd)
        }
        function onFailed(message) { win.problem = message }
        function onCurrentChanged() {
            win.problem = ""
            win.closing = null
            if (!Cerdr.terminals.current) newAgent.open(win.cwd)
        }
    }

    AgentList {
        id: agentList
        width: 250
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
        onCreateRequested: win.openNew()
        onCloseRequested: terminal => win.close(terminal)
    }

    Item {
        anchors { left: agentList.right; right: parent.right; top: parent.top; bottom: parent.bottom }

        // 只用来计算新终端的尺寸
        TerminalView {
            id: probe
            visible: false
            anchors { fill: parent; margins: 6 }
        }

        Repeater {
            model: Cerdr.terminals
            Workspace {
                anchors.fill: parent
                acceptsInput: !win.busy
            }
        }

        NewAgent {
            id: newAgent
            objectName: "newAgent"
            anchors.fill: parent
            visible: Cerdr.terminals.ready && (win.creating || !Cerdr.terminals.current)
            cancellable: Cerdr.terminals.current !== null
            programs: (win.settings.agents || [{ name: "Claude Code", command: "claude" }])
                          .concat([{ name: qsTr("终端"), command: "" }])
            onClosed: win.creating = false
        }

        Rectangle {
            readonly property string message:
                Shell.error
                || (!Shell.connected && Cerdr.terminals.count ? qsTr("与后台程序的连接已断开，按回车重新连接") : "")
                || (win.closing ? qsTr("“%1”还没有结束。回车关闭，Esc 取消").arg(win.closing.label.slice(0, 30)) : "")
                || win.problem
            visible: message !== ""
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 32
            color: win.closing ? Cerdr.theme.warningBackground : Cerdr.theme.noticeBackground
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
        // 确认关闭时接收键盘输入
        Item {
            focus: win.closing !== null
            onFocusChanged: if (focus) forceActiveFocus()
            Keys.onPressed: e => {
                e.accepted = true
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) Cerdr.terminals.close(win.closing)
                if ([Qt.Key_Return, Qt.Key_Enter, Qt.Key_Escape].includes(e.key)) win.closing = null
            }
        }
    }

    // 3.3 中改为触发规则
    Shortcut { sequence: "Ctrl+Shift+J"; onActivated: { win.creating = false; Cerdr.terminals.selectWaiting() } }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: win.openNew() }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: { win.creating = false; Cerdr.terminals.create({ cwd: win.folder() }) } }
    Shortcut { sequence: "Ctrl+Shift+W"; onActivated: win.close(Cerdr.terminals.current) }
    Shortcut { sequence: "Ctrl+Shift+Down"; onActivated: Cerdr.terminals.selectNext(1) }
    Shortcut { sequence: "Ctrl+Shift+Up"; onActivated: Cerdr.terminals.selectNext(-1) }
    Shortcut { enabled: !Shell.connected; sequence: "Return"; onActivated: Shell.open() }
}
