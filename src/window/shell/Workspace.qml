import QtQuick
import Cerdr

// 一个终端占据的界面。3.2 中改为工作区和自带的 terminal mod。
Item {
    id: root

    required property Terminal terminal
    // 键盘输入归这个终端
    property bool acceptsInput: true
    readonly property bool active: visible && acceptsInput
    onActiveChanged: if (active) view.forceActiveFocus()
    Component.onCompleted: if (active) view.forceActiveFocus()

    visible: Cerdr.terminals.current === terminal

    Rectangle {
        anchors.fill: parent
        color: view.background
    }

    TerminalView {
        id: view
        objectName: "terminal"
        anchors { fill: parent; margins: 6; bottomMargin: bar.visible ? bar.height + 6 : 6 }
        focus: true
        term: root.terminal.address
        Keys.onReturnPressed: e => {
            if (root.terminal.ended) Cerdr.terminals.restart(root.terminal)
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

    Rectangle {
        id: bar
        visible: root.terminal.ended
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 32
        color: Cerdr.theme.noticeBackground
        Text {
            anchors.centerIn: parent
            text: qsTr("程序已结束（代码 %1）。回车重新运行，Ctrl+Shift+W 关闭").arg(root.terminal.exitCode)
            color: Cerdr.theme.text
            font.pixelSize: Cerdr.theme.fontSize
        }
    }
}
