import QtQuick
import Cerdr

// 勾选框的样子。点击和按键由使用它的一方处理
Rectangle {
    property bool checked: false

    implicitWidth: 16
    implicitHeight: 16
    radius: 3
    opacity: enabled ? 1 : 0.35
    color: checked ? Cerdr.theme.accent : "transparent"
    border { width: checked ? 0 : 1; color: Cerdr.theme.textDim }
    Text {
        visible: parent.checked
        anchors.centerIn: parent
        text: "✓"
        color: Cerdr.theme.background
        font { pixelSize: 12; weight: Font.DemiBold }
    }
}
