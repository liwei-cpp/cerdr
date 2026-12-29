import QtQuick
import Cerdr

// 列表和菜单中的一项，鼠标经过和选中时变色。点击和按键由使用它的一方处理
Part {
    property real size: 34  // 样式没有写高度时使用
    readonly property alias mouseOver: mouse.hovered

    name: "item"
    hovered: mouseOver
    height: look.height ?? size
    corner: 4
    fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.hover : "transparent"
    HoverHandler { id: mouse }
}
