import QtQuick
import Cerdr

// 界面中有名字的一部分。样式中写了的照样式画，没有写的用这里给出的，见 docs/writing-mods.md “部件”。
// 不要直接设置 color、radius 和 border，否则样式不起作用
Rectangle {
    property alias name: used.part          // mod.json 的 parts 中的名称，或者公用控件的，例如 item
    property alias hovered: used.hovered
    property alias selected: used.selected
    property alias mark: used.mark          // 选中时原来靠什么表示：fill（默认）、border，或者为空
    property alias fill: used.ownFill       // 默认透明
    property alias corner: used.ownCorner
    property alias line: used.ownLine       // 默认是主题的 border
    property alias lineWidth: used.ownLineWidth
    readonly property Look look: PartLook { id: used }

    color: used.plainFill
    radius: used.shownCorner
    border { color: used.shownLine; width: used.plainLineWidth }
}
