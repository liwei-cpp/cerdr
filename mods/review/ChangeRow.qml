import QtQuick
import Cerdr
import "changes.js" as Changes

// 改动中的一行，以及写在它下面的意见
Column {
    id: root

    required property var modelData
    required property int index
    property var review          // Main.qml 的根元素
    property real numberWidth
    readonly property var row: modelData
    readonly property bool isLine: row.kind === "line"
    readonly property string key: isLine ? Changes.keyOf(row) : ""
    readonly property var notes: isLine ? review.notesAt[key] || [] : []
    readonly property bool writing: isLine && review.editing === key
    readonly property bool opens: (isLine || row.kind === "file") && review.canOpen(row.file)

    onHeightChanged: if (writing) review.reveal(index)  // 输入框不能有一部分在看不见的地方

    // 文件的名称
    Rectangle {
        visible: root.row.kind === "file"
        width: parent.width
        height: 32
        color: Cerdr.theme.raised
        Text {
            objectName: "fileName"
            anchors { left: parent.left; leftMargin: 10; right: counts.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
            text: root.row.from ? root.row.from + " → " + root.row.file : root.row.file || ""
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: Cerdr.theme.textStrong
            font.pixelSize: Cerdr.theme.fontSize
        }
        Text {
            id: opener
            objectName: "openFile"
            visible: root.opens
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            text: qsTr("打开")
            color: pointer.containsMouse ? Cerdr.theme.textStrong : Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.smallFontSize
            MouseArea {
                id: pointer
                anchors { fill: parent; margins: -6 }
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.review.openFile(root.row.file, Changes.firstChange(root.review.rows, root.row.file), root.index)
            }
        }
        Counts {
            id: counts
            anchors { right: opener.visible ? opener.left : parent.right; rightMargin: opener.visible ? 14 : 10; verticalCenter: parent.verticalCenter }
            added: root.row.added || 0
            removed: root.row.removed || 0
        }
    }
    // 中间省略了没有改动的部分
    Text {
        visible: root.row.kind === "hunk" || root.row.kind === "note"
        width: parent.width
        leftPadding: 10
        topPadding: 4
        bottomPadding: 4
        text: root.row.kind === "hunk" ? "⋯ " + root.row.text : root.row.text || ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    Rectangle {
        objectName: "line"
        readonly property var row: root.row
        visible: root.isLine
        width: parent.width
        height: code.height
        color: root.row.sign === "+" ? Cerdr.theme.addedBackground : root.row.sign === "-" ? Cerdr.theme.removedBackground
               : "transparent"
        Rectangle {
            anchors.fill: parent
            visible: mouse.hovered || root.writing
            color: Qt.alpha(Cerdr.theme.accent, 0.25)
        }
        HoverHandler { id: mouse; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.review.write(root.key, root.row) }
        Repeater {
            model: root.isLine ? [root.row.old, root.row.now] : []
            Text {
                required property int modelData
                required property int index
                x: index * (root.numberWidth + 6) + 4
                width: root.numberWidth
                horizontalAlignment: Text.AlignRight
                text: modelData || ""
                color: numbers.containsMouse ? Cerdr.theme.accent : Cerdr.theme.textDim
                font { family: code.font.family; pixelSize: code.font.pixelSize; underline: numbers.containsMouse }
            }
        }
        MouseArea {  // 点击行号打开文件的这一行，点击其余的地方写意见
            id: numbers
            objectName: "lineNumbers"
            visible: root.isLine && root.opens
            width: 2 * root.numberWidth + 14
            height: parent.height
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.review.openFile(root.row.file, root.row.at, root.index)
        }
        Text {
            x: 2 * root.numberWidth + 18
            text: root.isLine ? root.row.sign : ""
            color: Cerdr.theme.textDim
            font: code.font
        }
        Text {
            id: code
            x: 2 * root.numberWidth + 32
            width: parent.width - x - 6
            text: root.isLine ? root.row.text || " " : ""
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
            color: Cerdr.theme.text
            font { family: Cerdr.theme.terminalFont; pixelSize: Cerdr.theme.fontSize - 1 }
        }
    }

    Repeater {
        model: root.notes
        Note {
            required property int modelData  // 第几条意见
            visible: root.review.changing !== modelData
            x: 12
            width: root.width - 24
            comment: root.review.comments[modelData] || ({ text: "" })
            onEdit: root.review.change(modelData)
            onRemove: root.review.remove(modelData)
        }
    }
    Loader {
        active: root.writing
        visible: active
        x: 12
        width: root.width - 24
        sourceComponent: Editor { review: root.review }
    }
}
