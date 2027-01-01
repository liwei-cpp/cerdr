import QtQuick
import Cerdr

// 窗口自己的对话框的样子：标题、说明和按钮。按键由使用它的一方处理。不用时要设 visible: false
PopupBox {
    id: root

    property string name: ""       // 测试用它查找其中的元素
    property string title: ""
    property var reasons: []       // 每行一条，太长时省略
    property string note: ""
    default property alias extra: more.data  // 显示在 reasons 和 note 之间
    property var buttons: []       // 每一个是 { name, text }，不能按时加上 disabled
    property int chosen: 0         // 按回车就是按它，没有时为 -1
    property alias worktrees: trees  // 由用户选择一起删除哪些
    // 没有 reasons 和 worktrees 时，除了 extra 以外占用的高度，用来决定其中的列表能有多高
    readonly property real around: 2 * verticalPadding + heading.height + foot.height + 2 * spacing + (note ? noteText.height + spacing : 0)
    signal pressed(int index)

    box.objectName: name
    verticalPadding: 18
    spacing: 12

    Text {
        id: heading
        objectName: root.name + "Title"
        width: parent.width
        text: root.title
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
        color: Cerdr.theme.textStrong
        font.pixelSize: Cerdr.theme.fontSize + 2
    }
    Column {
        visible: root.reasons.length > 0
        width: parent.width
        spacing: 4
        Repeater {
            model: root.reasons
            Text {
                required property string modelData
                objectName: root.name + "Reason"
                width: parent.width
                text: modelData
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: Cerdr.theme.text
                font.pixelSize: Cerdr.theme.fontSize
            }
        }
    }
    WorktreeList {
        id: trees
        visible: items.length > 0
        width: parent.width
        maximumHeight: Math.max(92, root.height - 320)
    }
    Column {
        id: more
        visible: children.length > 0
        width: parent.width
    }
    Text {
        id: noteText
        objectName: root.name + "Note"
        visible: text !== ""
        width: parent.width
        text: root.note
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    Row {
        id: foot
        anchors.right: parent.right
        spacing: 10
        Repeater {
            model: root.buttons
            TextButton {
                required property var modelData
                required property int index
                objectName: root.name + "-" + modelData.name
                width: Math.max(76, implicitWidth)
                height: 32
                padding: 16
                text: modelData.text
                enabled: !modelData.disabled
                chosen: root.chosen === index
                onClicked: root.pressed(index)
            }
        }
    }
}
