import QtQuick
import Cerdr

// agent 在等用户改完 file。没有在等时为 null，不占地方
Rectangle {
    id: root
    property var file: null
    signal finish()
    signal saveAndFinish()

    visible: file !== null
    height: visible ? 44 : 0
    color: Cerdr.theme.sidebar

    Text {
        anchors { left: parent.left; leftMargin: 12; right: done.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        text: root.file ? qsTr("agent 在等你改完“%1”").arg(root.file.name) : ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Cerdr.theme.text
        font.pixelSize: Cerdr.theme.fontSize
    }
    Row {
        id: done
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        spacing: 6
        TextButton {
            objectName: "editorSaveAndFinish"
            visible: root.file !== null && root.file.dirty
            primary: true
            text: qsTr("保存并完成")
            onClicked: root.saveAndFinish()
        }
        TextButton {
            objectName: "editorFinish"
            primary: root.file !== null && !root.file.dirty
            text: root.file && root.file.dirty ? qsTr("不保存，直接完成") : qsTr("完成")
            onClicked: root.finish()
        }
    }
}
