import QtQuick
import Cerdr

// 带文字的按钮。宽度随文字变化
Rectangle {
    id: root
    property string text
    property bool primary: false  // 最主要的那个，用强调色
    property bool chosen: false   // 按回车就是按它，由使用它的一方处理按键
    property int padding: 12      // 文字左右的空白
    readonly property bool hovered: mouse.hovered
    signal clicked()

    implicitWidth: label.implicitWidth + 2 * padding
    implicitHeight: 28
    radius: 4
    opacity: enabled ? 1 : 0.5
    color: primary ? (mouse.hovered && enabled ? Cerdr.theme.accent : Cerdr.theme.accentBackground)
                   : mouse.hovered && enabled ? Cerdr.theme.selected : Cerdr.theme.raised
    border { width: chosen ? 2 : 0; color: Cerdr.theme.textStrong }

    HoverHandler { id: mouse }
    MouseArea {  // 不用 TapHandler：点击不能再落到下面的界面上，在可以滚动的列表里也不能被取消
        anchors.fill: parent
        onClicked: root.clicked()
    }
    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        textFormat: Text.PlainText
        color: Cerdr.theme.textStrong
        font.pixelSize: Cerdr.theme.fontSize
    }
}
