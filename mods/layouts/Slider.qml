import QtQuick
import Cerdr

// 一根滑杆，右边是能直接修改的数字。拖动时只有数字变化，放开以后才发出 chosen：每改一次都要重新读取 layout
Item {
    id: root
    property real from
    property real to
    property real value
    property bool whole: true  // 只能是整数
    readonly property real step: whole ? 1 : (to - from) / 100
    readonly property real shown: drag.pressed ? pointed : value
    property real pointed
    signal chosen(real value)
    signal done()  // 输入完了

    function near(v) {
        const n = Math.max(from, Math.min(to, v))
        return whole ? Math.round(n) : Number(n.toFixed(4))
    }
    function edit() {
        number.forceActiveFocus()
        number.selectAll()
    }

    implicitWidth: 120 + number.width
    implicitHeight: 24

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: 110
        height: 3
        radius: 1.5
        color: Cerdr.theme.border
        Rectangle {
            width: handle.x + handle.width / 2
            height: parent.height
            radius: 1.5
            color: Cerdr.theme.accent
        }
    }
    Rectangle {
        id: handle
        objectName: "sliderHandle"
        x: (track.width - width) * (root.shown - root.from) / Math.max(root.step, root.to - root.from)
        anchors.verticalCenter: parent.verticalCenter
        width: 12; height: 12; radius: 6
        color: drag.pressed || drag.containsMouse ? Cerdr.theme.textStrong : Cerdr.theme.accent
    }
    MouseArea {
        id: drag
        width: track.width
        height: parent.height
        hoverEnabled: true
        preventStealing: true  // 在可以滚动的列表里
        function pointAt(x) {
            const steps = Math.round((x - handle.width / 2) / (track.width - handle.width) * (root.to - root.from) / root.step)
            root.pointed = root.near(root.from + steps * root.step)
        }
        onPressed: e => {
            root.done()  // 正在输入的先生效
            pointAt(e.x)
        }
        onPositionChanged: e => { if (pressed) pointAt(e.x) }
        onReleased: if (root.pointed !== root.value) root.chosen(root.pointed)
    }
    ValueField {
        id: number
        objectName: "sliderValue"
        anchors.right: parent.right
        width: Cerdr.theme.fontSize * 2 + 24
        height: parent.height
        now: String(root.whole ? root.shown : Number(root.shown.toFixed(4)))
        // 超出范围的用最接近的
        read: text => text.trim() !== "" && isFinite(Number(text)) ? String(root.near(Number(text))) : ""
        onChosen: text => root.chosen(Number(text))
        onDone: root.done()
    }
}
