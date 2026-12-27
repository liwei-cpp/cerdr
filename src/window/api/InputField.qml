import QtQuick
import Cerdr

// 单行输入框。它不处理的按键（上下键、Tab、Esc 等）由使用它的一方用 Keys 处理
FocusScope {
    id: root
    property alias text: input.text
    property string hint         // 没有内容时显示
    property int padding: 10     // 文字左右的空白
    property alias border: box.border
    property alias input: input  // 其中的 TextInput，需要它的其它成员时使用
    signal accepted()
    function selectAll() { input.selectAll() }

    implicitWidth: 200
    implicitHeight: 34

    Rectangle {
        id: box
        anchors.fill: parent
        radius: 4
        color: Cerdr.theme.input
    }
    TextInput {
        id: input
        focus: true
        anchors { fill: parent; leftMargin: root.padding; rightMargin: root.padding }
        verticalAlignment: TextInput.AlignVCenter
        color: Cerdr.theme.textStrong
        selectionColor: Cerdr.theme.accentBackground
        font.pixelSize: Cerdr.theme.fontSize
        clip: true
        onAccepted: root.accepted()
    }
    Text {
        visible: input.text === "" && input.preeditText === ""
        anchors { fill: input }
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: root.hint
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
