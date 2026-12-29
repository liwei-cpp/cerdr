import QtQuick
import Cerdr
import "changes.js" as Changes

// 改动中每个文件开头的标题行
Part {
    id: root
    property var line  // 所在的 ChangeRow
    readonly property var row: line.row

    name: "fileRow"
    height: Math.max(24, look.height ?? 32)
    fill: Cerdr.theme.raised
    PartText {
        objectName: "fileName"
        look: root.look
        anchors { left: parent.left; leftMargin: root.look.padding ?? 10; right: counts.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
        text: root.row.from ? root.row.from + " → " + root.row.file : root.row.file || ""
        elide: Text.ElideMiddle
    }
    PartText {
        id: opener
        objectName: "openFile"
        look: root.look
        detail: true
        ink: pointer.containsMouse ? Cerdr.theme.textStrong : Cerdr.theme.textDim
        visible: root.line.opens
        anchors { right: parent.right; rightMargin: root.look.padding ?? 10; verticalCenter: parent.verticalCenter }
        text: qsTr("打开")
        MouseArea {
            id: pointer
            anchors { fill: parent; margins: -6 }
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.line.review.openFile(root.row.file, Changes.firstChange(root.line.review.rows, root.row.file), root.line.index)
        }
    }
    Counts {
        id: counts
        anchors { right: opener.visible ? opener.left : parent.right; rightMargin: opener.visible ? 14 : 10; verticalCenter: parent.verticalCenter }
        added: root.row.added || 0
        removed: root.row.removed || 0
    }
}
