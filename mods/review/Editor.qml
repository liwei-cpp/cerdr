import QtQuick
import Cerdr

// 填写一条意见。内容保存在 review.draft 中，滚动到看不见的地方也不会丢失
Column {
    id: root
    property var review
    spacing: 6
    topPadding: 6
    bottomPadding: 8

    Field {
        id: field
        objectName: "comment"
        width: parent.width
        hint: qsTr("写下意见，Ctrl+回车确定")
        onTextChanged: root.review.draft = text
        onAccepted: root.review.commit()
        onCancelled: root.review.discard()
        Component.onCompleted: {
            text = root.review.draft
            edit.cursorPosition = text.length
            if (root.review.takesFocus) edit.forceActiveFocus()
        }
    }
    Row {
        spacing: 8
        TextButton { objectName: "keepComment"; text: qsTr("确定"); primary: true; onClicked: root.review.commit() }
        TextButton { text: qsTr("放弃"); onClicked: root.review.discard() }
    }
}
