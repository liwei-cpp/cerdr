import QtQuick
import Cerdr

// 终端面板，agent 在其中运行。
Panel {
    id: root

    readonly property Terminal terminal: Cerdr.terminals.find(root.input.term)
    readonly property bool ended: terminal !== null && terminal.ended

    focusItem: view
    background: view.background
    // 几个终端用标题区分。程序没有设置标题时，用正在运行的程序或所在的目录
    title: !terminal ? "" : terminal.name || terminal.title || terminal.command ? terminal.label
           : terminal.program || Cerdr.shortPath(terminal.cwd)
    icon: terminal && terminal.agent ? pick(options.agentIcons) || "" : ""
    status: terminal ? terminal.status : ({})
    // 关闭终端会结束其中的程序，不论它是否在忙
    dirty: terminal !== null && terminal.running
    dirtyReason: dirty ? qsTr("%1 正在运行，关闭后会结束").arg(terminal.program || qsTr("程序")) : ""

    TerminalView {
        id: view
        objectName: "terminal"
        anchors { fill: parent; margins: 6; bottomMargin: bar.visible ? bar.height + 6 : 6 }
        term: root.input.term
        filled: false
        onLinkActivated: (on, values) => Cerdr.trigger(on, values)
        Keys.onReturnPressed: e => {
            if (root.ended) root.restart()
            else e.accepted = false
        }
    }

    // 滚动位置，在底部时不显示
    Rectangle {
        visible: view.scrollPosition + view.scrollSize < 0.9999
        anchors.right: parent.right
        anchors.rightMargin: 1
        width: 4
        radius: 2
        color: Cerdr.theme.scrollbar
        height: Math.max(24, view.height * view.scrollSize)
        y: 6 + (view.height - height) * view.scrollPosition / Math.max(0.0001, 1 - view.scrollSize)
    }

    Part {
        id: bar
        name: "notice"
        visible: root.ended
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: Math.max(24, look.height ?? 32)
        fill: Cerdr.theme.noticeBackground
        PartText {
            look: bar.look
            ink: Cerdr.theme.text
            anchors.centerIn: parent
            readonly property string closing: Cerdr.shortcuts["panel.close"] || ""
            text: root.ended ? qsTr("程序已结束（代码 %1）。回车重新运行").arg(root.terminal.exitCode)
                               + (closing ? qsTr("，%1 关闭").arg(closing) : "") : ""
        }
    }
}
