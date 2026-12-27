import QtQuick
import Cerdr
import Cerdr.Shell

// 面板里没有能用的 mod 时，说明原因，可以重新加载。标题栏不受影响，仍然可以关闭、拖动和换用别的 mod。
// 点击以后键盘在它这里，因此 Ctrl+Shift+W 关闭的是这个面板。
Item {
    id: root
    objectName: "unusable"

    required property PanelHost host
    readonly property PanelInfo about: host.info
    readonly property bool small: width < 240 || height < 160  // 放不下对话框，例如工具栏的位置
    readonly property string retry: host.retryable ? qsTr("重新加载") : ""

    visible: about !== null && about.status.state === "unusable"
    onVisibleChanged: if (visible && host.activeFocus) host.takeFocus()
    Keys.onPressed: e => {
        if ((e.key !== Qt.Key_Return && e.key !== Qt.Key_Enter) || e.isAutoRepeat || !retry) return
        e.accepted = true
        host.retry()
    }

    DialogBox {
        anchors.fill: parent
        visible: !root.small
        name: "unusable"
        title: qsTr("“%1”现在无法使用").arg(root.about ? root.about.title : "")
        note: root.about ? root.about.status.text : ""
        buttons: root.retry ? [{ name: "retry", text: root.retry }] : []
        chosen: root.activeFocus ? 0 : -1
        onPressed: root.host.retry()
        onPressedInside: root.forceActiveFocus()
        onPressedOutside: root.forceActiveFocus()
    }
    Text {
        visible: root.small
        anchors { fill: parent; margins: 8 }
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        elide: Text.ElideRight
        text: (root.about ? root.about.status.text : "") + (root.retry ? qsTr("（点击重新加载）") : "")
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.smallFontSize
        TapHandler { onTapped: if (root.retry) root.host.retry() }
    }
}
