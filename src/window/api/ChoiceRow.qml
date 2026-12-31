import QtQuick
import Cerdr

// 几项里选一个，排成一行，正在用的有底色。options 的每一项有 value 和 text，还可以有 name，即它的 objectName
Row {
    id: root
    property var options: []
    property var value
    signal chosen(var value)

    spacing: 2
    Repeater {
        model: root.options
        Part {
            id: option
            required property var modelData
            objectName: modelData.name || ""
            name: "tab"
            hovered: mouse.containsMouse
            selected: modelData.value === root.value
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            width: label.implicitWidth + 20
            height: 24
            corner: 4
            fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.raised : "transparent"
            PartText {
                id: label
                look: option.look
                ink: option.selected ? Cerdr.theme.textStrong : Cerdr.theme.text
                anchors.centerIn: parent
                text: option.modelData.text
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: if (!option.selected) root.chosen(option.modelData.value)
            }
        }
    }
}
