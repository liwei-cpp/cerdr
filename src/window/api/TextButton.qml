import QtQuick
import Cerdr

// 带文字的按钮。宽度随文字变化
Part {
    id: root
    property string text
    property bool primary: false  // 最主要的那个，用强调色
    property bool chosen: false   // 按回车就是按它，由使用它的一方处理按键
    property int padding: 12      // 文字左右的空白
    signal clicked()

    name: primary ? "primaryButton" : "button"
    hovered: mouse.hovered && enabled
    selected: chosen
    mark: "border"
    implicitWidth: label.implicitWidth + 2 * (look.padding ?? padding)
    implicitHeight: look.height ?? 28
    corner: 4
    opacity: enabled ? 1 : 0.5
    fill: primary ? (hovered ? Cerdr.theme.accent : Cerdr.theme.accentBackground) : hovered ? Cerdr.theme.selected : Cerdr.theme.raised
    line: Cerdr.theme.textStrong
    lineWidth: chosen ? 2 : 0

    HoverHandler { id: mouse }
    MouseArea {  // 不用 TapHandler：点击不能再落到下面的界面上，在可以滚动的列表里也不能被取消
        anchors.fill: parent
        onClicked: root.clicked()
    }
    PartText {
        id: label
        look: root.look
        anchors.centerIn: parent
        text: root.text
    }
}
