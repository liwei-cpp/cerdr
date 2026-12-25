import QtQuick
import Cerdr.Window

// 一个 agent 的布局实例。目前只有终端，以后 mod 的面板也放在这里。
Item {
    id: root

    required property string term
    required property Terminals terminals
    required property var host  // 所在的窗口
    readonly property var info: terminals.infos[term] || ({})
    readonly property bool ended: info.exit !== undefined
    // 键盘输入归这个实例
    readonly property bool active: visible && !host.busy
    onActiveChanged: if (active) view.forceActiveFocus()
    Component.onCompleted: if (active) view.forceActiveFocus()

    visible: terminals.current === term

    Rectangle {
        anchors.fill: parent
        color: view.background
    }

    TerminalView {
        id: view
        objectName: "terminal"
        anchors { fill: parent; margins: 6; bottomMargin: root.ended ? bar.height + 6 : 6 }
        focus: true
        link: root.terminals.link
        term: root.term
        fontFamily: root.host.fontFamily
        fontSize: root.host.fontSize
        onFontChanged: root.host.fontSize = fontSize  // 在任何一个终端里缩放，对全部终端生效
        Keys.onReturnPressed: e => {
            if (root.ended) root.terminals.restart(root.term)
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
        color: "#80a0a0a0"
        height: Math.max(24, view.height * view.scrollSize)
        y: 6 + (view.height - height) * view.scrollPosition / Math.max(0.0001, 1 - view.scrollSize)
    }

    Rectangle {
        id: bar
        visible: root.ended
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 32
        color: "#35404a"
        Text {
            anchors.centerIn: parent
            text: qsTr("程序已结束（代码 %1）。回车重新运行，Ctrl+Shift+W 关闭").arg(root.info.exit)
            color: "#e8e8e8"
        }
    }
}
