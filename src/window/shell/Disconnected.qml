import QtQuick
import Cerdr
import Cerdr.Shell

// 没有连接到后台程序时盖住整个窗口，请用户重新连接：这时的画面停在断开之前，点什么都没有反应。
// 重新连接以后，工作区的内容到齐了才消失。否则用户对着旧画面输入，而终端已经重新编号，会送进别的终端。
Item {
    id: root

    property bool shown: false   // 刚打开窗口、还在连接时不显示
    property bool trying: false  // 用户已经要求重新连接，还没有结果
    signal reconnect()

    function stopped() {
        shown = true
        trying = false
    }
    function retry() {
        trying = true
        reconnect()
    }

    Connections {
        target: Shell
        function onConnectedChanged() { if (!Shell.connected) root.stopped() }
        function onErrorChanged() { if (Shell.error) root.stopped() }
    }
    Connections {
        target: Cerdr.workspaces
        function onReadyChanged() { if (Cerdr.workspaces.ready) root.shown = root.trying = false }
    }
    Keys.onPressed: e => {
        e.accepted = true
        // 在终端里运行 cerdr stop 时，按住的回车不能算
        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !e.isAutoRepeat) retry()
    }

    DialogBox {
        anchors.fill: parent
        visible: root.shown
        name: "disconnected"
        title: Shell.error ? qsTr("没有连接到后台程序") : qsTr("后台程序已经停止")
        note: Shell.error || qsTr("按回车重新连接，工作区会恢复。现在的画面停在断开之前。")
        buttons: [{ name: "retry", text: root.trying ? qsTr("正在连接…") : qsTr("重新连接") }]
        onPressed: root.retry()
    }
}
