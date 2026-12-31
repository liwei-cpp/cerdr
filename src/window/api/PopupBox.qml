import QtQuick
import Cerdr

// 弹出的框：后面变暗，中间从上到下排列写在里面的元素，高度随内容变化。inCorner 时在右上角，后面不变暗，用于列表。
// 盖着的界面收不到鼠标；一直留着、不用时隐藏的，要设 visible: false。按键由使用它的一方处理
Item {
    id: root

    property rect area: Qt.rect(0, 0, width, height)  // 变暗的范围，框在它的中间
    property bool inCorner: false
    property color shade: inCorner ? "transparent" : Qt.alpha(Cerdr.theme.background, 0.6)
    property real boxWidth: Math.min(inCorner ? 320 : 400, width - 2 * edge)
    property int padding: inCorner ? 6 : 20
    property int verticalPadding: padding
    property alias spacing: content.spacing
    property alias box: box
    default property alias content: content.data
    readonly property int edge: inCorner ? 6 : 8  // 离四边至少多远
    signal pressedInside()   // 框里的空白处
    signal pressedOutside()

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onClicked: root.pressedOutside()
        onWheel: {}
    }
    Rectangle {
        x: root.area.x; y: root.area.y
        width: root.area.width; height: root.area.height
        color: root.shade
    }
    Part {
        id: box
        name: "popup"
        // area 可能比它窄，仍要完整地显示
        x: root.inCorner ? root.width - width - root.edge
                         : Math.round(Math.max(root.edge, Math.min(root.width - width - root.edge, root.area.x + (root.area.width - width) / 2)))
        y: root.inCorner ? root.edge
                         : Math.round(Math.max(root.edge, Math.min(root.height - height - root.edge, root.area.y + (root.area.height - height) / 2)))
        width: root.boxWidth
        height: content.height + 2 * root.verticalPadding
        corner: 8
        fill: Cerdr.theme.popup
        lineWidth: 1

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: root.pressedInside()
        }
        Column {
            id: content
            x: root.padding; y: root.verticalPadding
            width: parent.width - 2 * root.padding
        }
    }
}
