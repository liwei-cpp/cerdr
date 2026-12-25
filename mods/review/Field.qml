import QtQuick
import Cerdr

// 可以写多行的输入框，随内容变高。Ctrl+回车确定，Esc 放弃
Rectangle {
    id: root
    property alias text: edit.text
    property string hint
    property alias edit: edit
    signal accepted()
    signal cancelled()

    height: Math.min(edit.implicitHeight + 12, 160)
    radius: 4
    color: Cerdr.theme.input
    border { width: 1; color: edit.activeFocus ? Cerdr.theme.accent : Cerdr.theme.border }

    Flickable {
        id: area
        anchors { fill: parent; margins: 6 }
        contentHeight: edit.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        TextEdit {
            id: edit
            objectName: root.objectName + "Edit"
            width: area.width
            height: Math.max(implicitHeight, area.height)
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            selectByMouse: true
            color: Cerdr.theme.textStrong
            selectionColor: Cerdr.theme.accentBackground
            font.pixelSize: Cerdr.theme.fontSize
            onCursorRectangleChanged: {
                const r = cursorRectangle
                if (r.y < area.contentY) area.contentY = r.y
                else if (r.y + r.height > area.contentY + area.height) area.contentY = r.y + r.height - area.height
            }
            Keys.onPressed: e => {
                const enter = e.key === Qt.Key_Return || e.key === Qt.Key_Enter
                if (enter && (e.modifiers & Qt.ControlModifier)) root.accepted()
                else if (e.key === Qt.Key_Escape) root.cancelled()
                else return
                e.accepted = true
            }
        }
    }
    Text {
        visible: edit.text === "" && edit.preeditText === ""
        x: 6; y: 6
        text: root.hint
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
