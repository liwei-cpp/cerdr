import QtQuick
import Cerdr

// 关闭或换掉有内容会丢失的面板之前，请用户确认。显示在这个面板的中间；没有在问的时候什么也不显示。
// 默认选中“取消”，随手按下的回车不会丢失内容。
Item {
    id: root

    property QtObject about: null  // 有关的工作区或面板，它自行结束时自动变为空，不再询问
    property bool closing: false   // 是否在问关闭，这时再按一次关闭的快捷键就是同意
    property Item over: null       // 显示在它的中间
    property string title: ""
    property var reasons: []       // 会丢失什么
    property string note: ""
    property string agreeText: ""
    property var action: null      // 用户同意后执行
    property bool agreeing: false  // 选中的是同意

    readonly property rect area: about && over ? over.mapToItem(root, Qt.rect(0, 0, over.width, over.height))
                                               : Qt.rect(0, 0, width, height)

    // what 中是以上各项
    function ask(what) {
        agreeing = false
        closing = !!what.closing
        over = what.over
        title = what.title
        reasons = what.reasons
        note = what.note || ""
        agreeText = what.agree
        action = what.action
        about = what.about
    }
    function agree() {
        about = null
        action()
    }

    Keys.onPressed: e => {
        e.accepted = true
        if ([Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Left, Qt.Key_Right].includes(e.key)) agreeing = !agreeing
        else if (e.key === Qt.Key_Escape) about = null
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            if (agreeing) agree()
            else about = null
        }
    }

    MouseArea {  // 点击别处就是取消，不落到后面的界面上
        anchors.fill: parent
        visible: root.about !== null  // 只停用时仍然盖着整个窗口，下面的鼠标样式都不起作用
        hoverEnabled: true
        onClicked: root.about = null
        onWheel: {}
    }
    Rectangle {
        visible: root.about !== null
        x: root.area.x; y: root.area.y
        width: root.area.width; height: root.area.height
        color: Qt.alpha(Cerdr.theme.background, 0.6)
    }
    Rectangle {
        id: box
        objectName: "question"
        visible: root.about !== null
        // 面板可能比它窄，仍要完整地显示在窗口里
        x: Math.round(Math.max(8, Math.min(root.width - width - 8, root.area.x + (root.area.width - width) / 2)))
        y: Math.round(Math.max(8, Math.min(root.height - height - 8, root.area.y + (root.area.height - height) / 2)))
        width: Math.min(400, root.width - 16)
        height: content.height + 36
        radius: 8
        color: Cerdr.theme.sidebar
        border { color: Cerdr.theme.border; width: 1 }

        MouseArea { anchors.fill: parent }  // 点在空白处不算取消
        Column {
            id: content
            x: 20; y: 18
            width: parent.width - 40
            spacing: 12

            Text {
                objectName: "questionTitle"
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
                width: parent.width
                spacing: 4
                Repeater {
                    model: root.reasons
                    Text {
                        required property string modelData
                        objectName: "questionReason"
                        width: parent.width
                        text: modelData
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Cerdr.theme.text
                        font.pixelSize: Cerdr.theme.fontSize
                    }
                }
            }
            Text {
                visible: text !== ""
                width: parent.width
                text: root.note
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            Row {
                anchors.right: parent.right
                spacing: 10
                Repeater {
                    model: [{ name: "cancel", text: qsTr("取消") }, { name: "agree", text: root.agreeText }]
                    Rectangle {
                        id: button
                        required property var modelData
                        required property int index
                        objectName: "question-" + modelData.name
                        width: Math.max(76, label.implicitWidth + 32)
                        height: 32
                        radius: 4
                        color: mouse.containsMouse ? Cerdr.theme.selected : Cerdr.theme.raised
                        border { width: root.agreeing === (index === 1) ? 2 : 0; color: Cerdr.theme.textStrong }
                        Text {
                            id: label
                            anchors.centerIn: parent
                            text: button.modelData.text
                            color: Cerdr.theme.textStrong
                            font.pixelSize: Cerdr.theme.fontSize
                        }
                        MouseArea {
                            id: mouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: button.index === 1 ? root.agree() : root.about = null
                        }
                    }
                }
            }
        }
    }
}
