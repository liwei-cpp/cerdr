import QtQuick
import Cerdr

// 勾选框的样子。点击和按键由使用它的一方处理
Part {
    property bool checked: false

    implicitWidth: 16
    implicitHeight: 16
    name: "check"
    selected: checked
    corner: 3
    opacity: enabled ? 1 : 0.35
    fill: checked ? Cerdr.theme.accent : "transparent"
    line: Cerdr.theme.textDim
    lineWidth: checked ? 0 : 1
    Text {
        visible: parent.checked
        anchors.centerIn: parent
        text: "✓"
        color: parent.look.text ?? Cerdr.theme.background
        font { pixelSize: 12; weight: Font.DemiBold }
    }
}
