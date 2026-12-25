import QtQuick
import Cerdr.Window

Window {
    id: win
    width: 1200
    height: 720
    visible: true
    color: "#1e1e1e"
    title: terminals.current ? terminals.name(terminals.infos[terminals.current]) : "cerdr"

    property var settings: ({})
    property string cwd: ""
    property string fontFamily: settings.fontFamily || "monospace"
    property real fontSize: settings.fontSize || 11
    property string problem: ""
    property bool creating: false     // 正在选择要新建的 agent
    property string closing: ""       // 等待用户确认关闭的终端
    readonly property alias terminals: terminals
    // 键盘输入暂时不归终端
    readonly property bool busy: newAgent.visible || closing !== "" || agentList.editing !== ""

    function folder() {
        const info = terminals.infos[terminals.current]
        return (info && info.cwd) || cwd
    }
    function openNew() {
        newAgent.open(folder())
        creating = true
    }
    // 正在工作或等待用户的 agent，关闭前先确认
    function close(term) {
        const info = terminals.infos[term]
        if (!info) return
        const state = info.status ? info.status.state : ""
        if (state === "working" || state === "blocked") closing = term
        else terminals.close(term)
    }

    ServerLink {
        id: link
        Component.onCompleted: open()
    }

    Terminals {
        id: terminals
        objectName: "terminals"
        link: link
        newSize: () => probe.sizeParams()
        onLoaded: {
            win.problem = ""
            if (list.count === 0) newAgent.open(win.cwd)
        }
        onFailed: message => win.problem = message
        onInfosChanged: if (win.closing && !infos[win.closing]) win.closing = ""
        onCurrentChanged: {
            win.problem = ""
            win.closing = ""
            if (!current) newAgent.open(win.cwd)
        }
    }

    AgentList {
        id: agentList
        terminals: terminals
        width: 250
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
        onCreateRequested: win.openNew()
        onCloseRequested: term => win.close(term)
    }

    Item {
        id: area
        anchors { left: agentList.right; right: parent.right; top: parent.top; bottom: parent.bottom }

        // 只用来计算新终端的尺寸
        TerminalView {
            id: probe
            visible: false
            anchors { fill: parent; margins: 6 }
            fontFamily: win.fontFamily
            fontSize: win.fontSize
        }

        Repeater {
            model: terminals.list
            Workspace {
                anchors.fill: parent
                terminals: win.terminals
                host: win
            }
        }

        NewAgent {
            id: newAgent
            objectName: "newAgent"
            anchors.fill: parent
            visible: terminals.ready && (win.creating || terminals.current === "")
            cancellable: terminals.current !== ""
            terminals: win.terminals
            programs: (win.settings.agents || [{ name: "Claude Code", command: "claude" }])
                          .concat([{ name: qsTr("终端"), command: "" }])
            onClosed: win.creating = false
        }

        Rectangle {
            id: bar
            readonly property string message:
                link.error || (!link.ready && terminals.list.count ? qsTr("与后台程序的连接已断开，按回车重新连接") : "")
                || (win.closing ? qsTr("“%1”还没有结束。回车关闭，Esc 取消")
                                      .arg(terminals.name(terminals.infos[win.closing] || {}).slice(0, 30)) : "")
                || win.problem
            visible: message !== ""
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 32
            color: win.closing ? "#6a4a20" : "#35404a"
            Text {
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 24)
                elide: Text.ElideRight
                text: parent.message
                textFormat: Text.PlainText
                color: "#e8e8e8"
            }
            TapHandler { onTapped: win.problem = "" }
        }
        Item {
            focus: win.closing !== ""
            onFocusChanged: if (focus) forceActiveFocus()
            Keys.onPressed: e => {
                e.accepted = true
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) terminals.close(win.closing)
                if ([Qt.Key_Return, Qt.Key_Enter, Qt.Key_Escape].includes(e.key)) win.closing = ""
            }
        }
    }

    Shortcut { sequence: "Ctrl+Shift+J"; onActivated: { win.creating = false; terminals.selectWaiting() } }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: win.openNew() }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: { win.creating = false; terminals.create({ cwd: win.folder() }) } }
    Shortcut { sequence: "Ctrl+Shift+W"; onActivated: win.close(terminals.current) }
    Shortcut { sequence: "Ctrl+Shift+Down"; onActivated: terminals.selectNext(1) }
    Shortcut { sequence: "Ctrl+Shift+Up"; onActivated: terminals.selectNext(-1) }
    Shortcut {
        enabled: !link.ready
        sequences: ["Return"]
        onActivated: link.open()
    }
}
