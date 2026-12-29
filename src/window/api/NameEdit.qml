import QtQuick
import Cerdr

// 改名时盖在原来的文字上的输入框，平时隐藏。回车确定，Esc 或者转去做别的时取消
TextInput {
    id: root

    required property Text over  // 原来的文字
    signal renamed(string name)

    function open(name) {
        text = name
        visible = true
        forceActiveFocus()
        selectAll()
    }

    visible: false
    anchors { left: over.left; right: parent.right; baseline: over.baseline }
    color: over.color
    font: over.font
    clip: true
    onActiveFocusChanged: if (!activeFocus) visible = false
    Keys.onEscapePressed: visible = false
    onAccepted: {
        visible = false
        renamed(text)
    }
}
