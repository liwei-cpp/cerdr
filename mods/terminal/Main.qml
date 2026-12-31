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
    shortcuts: ended ? [{ keys: "Enter", text: qsTr("重新运行") }] : [
        { keys: "Ctrl+Click", text: qsTr("打开网址或文件") },
        { keys: "Ctrl+Shift+C", text: qsTr("复制选中的文字") },
        { keys: "Ctrl+Shift+V", text: qsTr("粘贴") },
        { keys: "Shift+Ins", text: qsTr("粘贴刚才选中的文字，不需要先复制") },
        { keys: "Ctrl+Shift+A", text: qsTr("全选") },
        { keys: ["Shift+PgUp", "Shift+PgDown"], text: qsTr("翻看以前的输出") },
        { keys: ["Ctrl++", "Ctrl+-"], text: qsTr("放大和缩小文字") }
    ]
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

    // 滚动条，可以拖动。在底部时，鼠标移到右边才显示。全屏程序没有历史输出，不占用它的点击
    MouseArea {
        id: strip
        objectName: "scrollbar"
        readonly property real room: height - thumb.height
        property real grip: 0  // 按在滚动条的什么地方

        function follow(y) { view.scrollTo((y - grip) / Math.max(1, room) * (1 - view.scrollSize)) }

        visible: view.scrollSize < 0.9999
        anchors { right: parent.right; top: view.top; bottom: view.bottom }
        width: 10
        hoverEnabled: true
        preventStealing: true
        onPressed: e => {
            // 按在别处时，滚动条的中间移到那里
            grip = e.y >= thumb.y && e.y <= thumb.y + thumb.height ? e.y - thumb.y : thumb.height / 2
            follow(e.y)
        }
        onPositionChanged: e => { if (pressed) follow(e.y) }

        Rectangle {
            id: thumb
            objectName: "scrollthumb"
            readonly property bool near: strip.containsMouse || strip.pressed
            visible: near || view.scrollPosition + view.scrollSize < 0.9999
            anchors.right: parent.right
            anchors.rightMargin: 1
            width: near ? 8 : 4
            radius: width / 2
            color: Cerdr.theme.scrollbar
            height: Math.max(24, strip.height * view.scrollSize)
            y: strip.room * view.scrollPosition / Math.max(0.0001, 1 - view.scrollSize)
        }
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
