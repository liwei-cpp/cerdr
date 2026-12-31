import QtQuick
import Cerdr

// 打开的几个文件，只有一个时不占地方
ListView {
    id: root
    property var files: []
    property var current: null
    signal chosen(file: var)
    signal closed(file: var)

    visible: files.length > 1
    height: visible ? 30 : 0
    orientation: ListView.Horizontal
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    spacing: 2
    model: files
    currentIndex: files.indexOf(current)  // 太多时滚动到它
    highlightMoveDuration: 0

    // 有同名的时加上所在的目录
    function label(file) {
        const parts = file.path.split("/")
        return files.some(f => f !== file && f.name === file.name) ? parts.slice(-2).join("/") : file.name
    }

    delegate: Item {
        id: tab
        required property var modelData
        readonly property bool shown: modelData === root.current
        objectName: "editorTab-" + modelData.name
        width: Math.min(260, name.x + name.implicitWidth + 28)
        height: root.height
        Part {
            id: box
            name: "tab"
            hovered: over.hovered
            selected: tab.shown
            anchors { fill: parent; topMargin: 3; bottomMargin: 3 }
            corner: 4
            fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.raised : "transparent"
        }
        HoverHandler { id: over }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton
            onClicked: e => e.button === Qt.MiddleButton ? root.closed(tab.modelData) : root.chosen(tab.modelData)
        }
        PartText {
            id: name
            look: box.look
            meaning: tab.modelData.trouble !== "" ? Cerdr.theme.waiting : undefined
            ink: tab.shown ? Cerdr.theme.textStrong : Cerdr.theme.text
            x: 10
            width: tab.width - x - 28
            anchors.verticalCenter: parent.verticalCenter
            text: root.label(tab.modelData)
            font.italic: tab.modelData.passing
            elide: Text.ElideMiddle
        }
        PartText {  // 有没保存的修改时是圆点，鼠标移上来变成 ✕
            look: box.look
            detail: true
            ink: cross.containsMouse ? Cerdr.theme.textStrong : Cerdr.theme.textDim
            objectName: "editorTabClose-" + tab.modelData.name
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
            width: 16
            horizontalAlignment: Text.AlignHCenter
            visible: tab.modelData.dirty || over.hovered || tab.shown
            text: tab.modelData.dirty && !cross.containsMouse ? "●" : "✕"
            MouseArea {
                id: cross
                anchors { fill: parent; margins: -4 }
                hoverEnabled: true
                onClicked: root.closed(tab.modelData)
            }
        }
    }
}
