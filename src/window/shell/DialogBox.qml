import QtQuick
import Cerdr

// 窗口自己的对话框的样子：后面变暗，中间是标题、说明和按钮。按键由使用它的一方处理。
// 盖着的界面收不到鼠标；不用时要设 visible: false
Item {
    id: root

    property string name: ""       // 测试用它查找其中的元素
    property rect area: Qt.rect(0, 0, width, height)  // 变暗的范围，对话框在它的中间
    property string title: ""
    property var reasons: []       // 每行一条，太长时省略
    property string note: ""
    property var buttons: []       // 每一个是 { name, text }
    property int chosen: 0         // 按回车就是按它，没有时为 -1
    signal pressed(int index)
    signal pressedInside()   // 对话框的空白处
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
        color: Qt.alpha(Cerdr.theme.background, 0.6)
    }
    Rectangle {
        objectName: root.name
        // 面板可能比它窄，仍要完整地显示在窗口里
        x: Math.round(Math.max(8, Math.min(root.width - width - 8, root.area.x + (root.area.width - width) / 2)))
        y: Math.round(Math.max(8, Math.min(root.height - height - 8, root.area.y + (root.area.height - height) / 2)))
        width: Math.min(400, root.width - 16)
        height: content.height + 36
        radius: 8
        color: Cerdr.theme.sidebar
        border { color: Cerdr.theme.border; width: 1 }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: root.pressedInside()
        }
        Column {
            id: content
            x: 20; y: 18
            width: parent.width - 40
            spacing: 12

            Text {
                objectName: root.name + "Title"
                width: parent.width
                text: root.title
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: Cerdr.theme.textStrong
                font.pixelSize: Cerdr.theme.fontSize + 2
            }
            Column {
                visible: root.reasons.length > 0
                width: parent.width
                spacing: 4
                Repeater {
                    model: root.reasons
                    Text {
                        required property string modelData
                        objectName: root.name + "Reason"
                        width: parent.width
                        text: modelData
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Cerdr.theme.text
                        font.pixelSize: Cerdr.theme.fontSize
                    }
                }
            }
            Text {
                objectName: root.name + "Note"
                visible: text !== ""
                width: parent.width
                text: root.note
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            Row {
                anchors.right: parent.right
                spacing: 10
                Repeater {
                    model: root.buttons
                    Rectangle {
                        id: button
                        required property var modelData
                        required property int index
                        objectName: root.name + "-" + modelData.name
                        width: Math.max(76, label.implicitWidth + 32)
                        height: 32
                        radius: 4
                        color: mouse.containsMouse ? Cerdr.theme.selected : Cerdr.theme.raised
                        border { width: root.chosen === index ? 2 : 0; color: Cerdr.theme.textStrong }
                        Text {
                            id: label
                            anchors.centerIn: parent
                            text: button.modelData.text
                            color: Cerdr.theme.textStrong
                            font.pixelSize: Cerdr.theme.fontSize
                        }
                        MouseArea {
                            id: mouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.pressed(button.index)
                        }
                    }
                }
            }
        }
    }
}
