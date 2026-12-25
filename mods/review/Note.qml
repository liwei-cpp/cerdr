import QtQuick
import Cerdr

// 已经写好的一条意见，点击可以修改
Rectangle {
    id: root
    objectName: "note"
    property var comment
    property bool showPlace: false
    signal edit()
    signal remove()

    height: content.height + 12
    radius: 4
    color: mouse.hovered ? Cerdr.theme.selected : Cerdr.theme.raised
    border { width: 1; color: Cerdr.theme.border }
    HoverHandler { id: mouse }
    TapHandler { onTapped: root.edit() }

    Column {
        id: content
        x: 8; y: 6
        width: parent.width - 40
        Text {
            visible: root.showPlace
            width: parent.width
            text: qsTr("%1 原第 %2 行，这一行已经变化").arg(root.comment.file).arg(root.comment.line)
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: Cerdr.theme.textNote
            font.pixelSize: Cerdr.theme.smallFontSize
        }
        Text {
            width: parent.width
            text: root.comment.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Cerdr.theme.textStrong
            font.pixelSize: Cerdr.theme.fontSize
        }
    }
    Text {
        objectName: "removeNote"
        visible: mouse.hovered
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
        text: "✕"
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
        TapHandler { onTapped: root.remove() }
    }
}
