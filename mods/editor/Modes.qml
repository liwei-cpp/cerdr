import QtQuick
import Cerdr

// 选择编辑还是预览。只有 Markdown 文件可以预览，其它文件不占地方
Row {
    id: root
    property var file: null
    signal chosen(reading: bool)

    visible: file !== null && file.markdown
    height: visible ? 30 : 0
    width: visible ? implicitWidth : 0
    spacing: 2

    Repeater {
        model: [qsTr("编辑"), qsTr("预览")]
        delegate: Item {
            id: mode
            required property string modelData
            required property int index
            readonly property bool now: root.file !== null && root.file.reading === (index === 1)
            objectName: "editorMode-" + index
            width: name.implicitWidth + 20
            height: root.height
            Part {
                id: box
                name: "tab"
                hovered: mouse.containsMouse
                selected: mode.now
                anchors { fill: parent; topMargin: 3; bottomMargin: 3 }
                corner: 4
                fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.raised : "transparent"
            }
            PartText {
                id: name
                look: box.look
                ink: mode.now ? Cerdr.theme.textStrong : Cerdr.theme.text
                anchors.centerIn: parent
                text: mode.modelData
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: if (!mode.now) root.chosen(mode.index === 1)
            }
        }
    }
}
