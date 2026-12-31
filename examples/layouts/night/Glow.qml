import QtQuick
import Cerdr

// layout 的效果，画在每个面板上层：运行中时一道光沿着边框转圈，等用户处理时边框一直亮着。
// 在 layout.json 中使用："panel": [{ "function": "panel.bar" }, { "effect": "Glow.qml", "options": { "speed": 16 } }]
Panel {
    id: root
    objectName: "glow"

    readonly property string doing: target ? target.status.state : ""
    readonly property bool moving: visible && doing === "working"  // 看不见时不必重画
    readonly property real around: 2 * (width + height)
    readonly property real speed: options.speed || 16  // 每次走多远，像素
    property real head: 0  // 光走到哪里，从左上角起顺时针计算

    Timer {  // 每秒 20 次已经足够连贯；每次都要重画整个窗口，不必更快
        interval: 50
        repeat: true
        running: root.moving
        onTriggered: root.head = (root.head + root.speed) % root.around
    }

    // 边框上从 head 往回数的一小段，越靠后越暗
    Repeater {
        model: root.moving ? 24 : 0
        Rectangle {
            required property int index
            readonly property real at: (root.head - index * 8 + root.around) % root.around
            readonly property int side: at < root.width ? 0 : at < root.width + root.height ? 1 : at < 2 * root.width + root.height ? 2 : 3
            readonly property bool flat: side % 2 === 0  // 在上边或下边
            width: flat ? 8 : 2
            height: flat ? 2 : 8
            x: [at, root.width - 2, 2 * root.width + root.height - at - 8, 0][side]
            y: [0, at - root.width, root.height - 2, root.around - at - 8][side]
            color: Cerdr.theme.working
            opacity: 1 - index / 24
        }
    }
    Rectangle {
        objectName: "glowWaiting"
        anchors.fill: parent
        visible: root.doing === "blocked"
        radius: Cerdr.theme.radius
        color: "transparent"
        border { width: 2; color: Cerdr.theme.waiting }
    }
}
