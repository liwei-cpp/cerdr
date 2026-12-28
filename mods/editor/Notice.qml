import QtQuick
import Cerdr

// 显示在文件上方的一条说明，以及可以选择的做法。文字为空时不占地方
FocusScope {
    id: root
    property string text
    property var choices: []  // 每项有 text 和 action。第一个是默认的，最后一个是什么也不做
    property int chosen: 0
    // 面板较窄时，按钮放在文字下面
    readonly property bool narrow: width - buttons.width - 32 < Math.min(label.implicitWidth, 260)

    onChoicesChanged: chosen = 0
    visible: text !== ""
    implicitHeight: !visible ? 0 : narrow ? label.height + buttons.height + 20 : Math.max(label.height, buttons.height) + 12

    Keys.onPressed: e => {
        e.accepted = true
        if ([Qt.Key_Tab, Qt.Key_Right].includes(e.key)) chosen = (chosen + 1) % choices.length
        else if ([Qt.Key_Backtab, Qt.Key_Left].includes(e.key)) chosen = (chosen + choices.length - 1) % choices.length
        else if (e.key === Qt.Key_Escape) choices[choices.length - 1].action()
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) choices[chosen].action()
    }

    Rectangle {
        anchors.fill: parent
        color: Cerdr.theme.warningBackground
    }
    Text {
        id: label
        objectName: "editorNotice"
        x: 12
        y: root.narrow ? 6 : (root.height - height) / 2
        width: root.width - 24 - (root.narrow ? 0 : buttons.width + 8)
        text: root.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Cerdr.theme.textStrong
        font.pixelSize: Cerdr.theme.fontSize
    }
    Row {
        id: buttons
        x: root.width - width - 8
        y: root.narrow ? root.height - height - 6 : (root.height - height) / 2
        spacing: 6
        Repeater {
            model: root.choices
            delegate: TextButton {
                required property var modelData
                required property int index
                objectName: "editorChoice-" + index
                text: modelData.text
                primary: index === 0
                chosen: root.activeFocus && index === root.chosen
                onClicked: modelData.action()
            }
        }
    }
}
