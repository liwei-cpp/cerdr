import QtQuick
import Cerdr

// 部件中 Rectangle 画不出来的：阴影、渐变、图片，以及只画几边的边框。由 PartLook 在样式写了这些时建立
Item {
    id: root
    required property PartLook look
    readonly property int blur: look.shadowSize ?? 0
    readonly property int steps: Math.max(1, Math.min(6, blur))

    anchors.fill: parent
    z: -1  // 在部件的内容下面
    Repeater {  // 阴影由几层半透明的叠成，软件绘制时也有
        model: root.look.shadow === undefined ? 0 : root.steps
        Rectangle {
            required property int index
            readonly property real grow: root.blur * (index + 1) / root.steps
            anchors { fill: parent; margins: -grow }
            transform: Translate { x: root.look.shadowOffset ?? 0; y: root.look.shadowOffset ?? 0 }
            radius: root.look.shownCorner + grow
            color: Qt.alpha(root.look.shadow, root.look.shadow.a / root.steps)
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: root.look.sides ? 0 : root.look.shownCorner
        color: root.look.shownFill
        gradient: root.look.fillTo === undefined ? null : shade.createObject(this)
        border { color: root.look.shownLine; width: root.look.sides ? 0 : root.look.shownLineWidth }
    }
    Component {
        id: shade
        Gradient {
            orientation: root.look.across ? Gradient.Horizontal : Gradient.Vertical
            GradientStop { position: 0; color: root.look.shownFill }
            GradientStop { position: 1; color: root.look.fillTo ?? root.look.shownFill }
        }
    }
    Loader {
        active: root.look.image !== undefined
        anchors.fill: parent
        sourceComponent: BorderImage {
            // 拉长中间的部分时，紧挨着它的一像素会被混进来，变成很宽的渐变，因此多留一像素不拉长
            readonly property int written: root.look.edges ?? 0
            readonly property bool roomy: Math.min(sourceSize.width, sourceSize.height) > 2 * written + 2
            readonly property int edge: written + (written && roomy && !root.look.tile ? 1 : 0)
            readonly property int mode: root.look.tile ? BorderImage.Repeat : BorderImage.Stretch
            source: root.look.image ?? ""
            border { left: edge; right: edge; top: edge; bottom: edge }
            horizontalTileMode: mode
            verticalTileMode: mode
        }
    }
    Repeater {
        model: root.look.sides ?? []
        Rectangle {
            required property string modelData
            readonly property bool upright: modelData === "left" || modelData === "right"
            x: modelData === "right" ? root.width - width : 0
            y: modelData === "bottom" ? root.height - height : 0
            width: upright ? root.look.shownLineWidth : root.width
            height: upright ? root.height : root.look.shownLineWidth
            color: root.look.shownLine
        }
    }
}
