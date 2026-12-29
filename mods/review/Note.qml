import QtQuick
import Cerdr

// 已经写好的一条意见，点击可以修改
Part {
    id: root
    objectName: "note"
    name: "note"
    property var comment
    property bool showPlace: false
    signal edit()
    signal remove()

    height: content.height + 12
    hovered: mouse.hovered
    corner: 4
    fill: hovered ? Cerdr.theme.selected : Cerdr.theme.raised
    lineWidth: 1
    HoverHandler { id: mouse }
    TapHandler { onTapped: root.edit() }

    Column {
        id: content
        x: root.look.padding ?? 8
        y: 6
        width: parent.width - x - 32
        PartText {
            look: root.look
            detail: true
            ink: Cerdr.theme.textNote
            visible: root.showPlace
            width: parent.width
            text: qsTr("%1 原第 %2 行，这一行已经变化").arg(root.comment.file).arg(root.comment.line)
            elide: Text.ElideMiddle
        }
        PartText {
            look: root.look
            width: parent.width
            text: root.comment.text
            wrapMode: Text.Wrap
        }
    }
    PartText {
        look: root.look
        detail: true
        size: Cerdr.theme.fontSize
        objectName: "removeNote"
        visible: mouse.hovered
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
        text: "✕"
        TapHandler { onTapped: root.remove() }
    }
}
