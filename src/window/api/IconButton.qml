import QtQuick
import Cerdr

// 平时没有底色的图标按钮，例如工具栏和标题栏上的。selected 表示已经打开
Part {
    id: root
    property url icon
    property string label             // 没有图标时显示的文字
    property real iconSize: 16
    property var tint: undefined      // 有特别含义的颜色，样式不改变它
    property Look around: null        // 所在横条的 look，没有单独写颜色时与其中的文字相同
    readonly property alias mouseOver: mouse.hovered
    signal clicked()

    name: "iconButton"
    hovered: mouseOver
    width: iconSize + 14
    height: look.height ?? iconSize + 10
    corner: 4
    fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.raised : "transparent"
    HoverHandler { id: mouse }
    TapHandler { onTapped: root.clicked() }
    Icon {
        anchors.centerIn: parent
        width: root.iconSize
        height: width
        source: root.icon
        relativeTo: root
        color: root.tint ?? root.look.text ?? root.around?.text ?? Cerdr.theme.icon
    }
    PartText {
        look: root.look
        ink: root.around?.text ?? Cerdr.theme.text
        visible: root.icon.toString() === ""
        anchors.centerIn: parent
        text: root.label
    }
}
