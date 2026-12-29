import QtQuick
import Cerdr

// 单行输入框。它不处理的按键（上下键、Tab、Esc 等）由使用它的一方用 Keys 处理
FocusScope {
    id: root
    property alias text: input.text
    property string hint         // 没有内容时显示
    property int padding: 10     // 文字左右的空白
    property alias line: box.line            // 边框，默认没有
    property alias lineWidth: box.lineWidth
    property alias input: input  // 其中的 TextInput，需要它的其它成员时使用
    signal accepted()
    function selectAll() { input.selectAll() }

    implicitWidth: 200
    implicitHeight: box.look.height ?? 34

    Part {
        id: box
        name: "input"
        selected: input.activeFocus
        mark: ""
        anchors.fill: parent
        corner: 4
        fill: Cerdr.theme.input
    }
    TextInput {
        id: input
        focus: true
        anchors { fill: parent; leftMargin: box.look.padding ?? root.padding; rightMargin: box.look.padding ?? root.padding }
        verticalAlignment: TextInput.AlignVCenter
        color: box.look.text ?? Cerdr.theme.textStrong
        selectionColor: Cerdr.theme.accentBackground
        font: note.font
        clip: true
        onAccepted: root.accepted()
    }
    PartText {
        id: note
        look: box.look
        detail: true
        size: Cerdr.theme.fontSize
        visible: input.text === "" && input.preeditText === ""
        anchors { fill: input }
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: root.hint
    }
}
