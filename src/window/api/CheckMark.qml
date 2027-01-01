import QtQuick
import Cerdr

// 勾选框的样子。点击和按键由使用它的一方处理
Part {
    property bool checked: false
    property bool partial: false  // 代表几项，只选了其中一部分

    implicitWidth: 16
    implicitHeight: 16
    name: "check"
    selected: checked || partial
    corner: 3
    opacity: enabled ? 1 : 0.35
    fill: selected ? Cerdr.theme.accent : "transparent"
    line: Cerdr.theme.textDim
    lineWidth: selected ? 0 : 1
    Text {
        visible: parent.checked && !parent.partial
        anchors.centerIn: parent
        text: "✓"
        color: parent.look.text ?? Cerdr.theme.background
        font { pixelSize: 12; weight: Font.DemiBold }
    }
    Rectangle {
        visible: parent.partial
        anchors.centerIn: parent
        width: 8; height: 2
        color: parent.look.text ?? Cerdr.theme.background
    }
}
