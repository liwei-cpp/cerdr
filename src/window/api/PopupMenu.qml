import QtQuick
import Cerdr

// 右键菜单。放在 mod 的最上层并充满它，平时隐藏；用 open 打开。
// 选了一项、点击别处、按 Esc 或者转到别的面板时关闭
FocusScope {
    id: root

    property var items: []  // 每项有 text 和 run
    property int selected: -1
    property point place  // 右键点击的位置

    // at 是相对于 item 的位置，放不下时向里移动
    function open(item, at, list) {
        place = mapFromItem(item, at.x, at.y)
        items = list
        selected = -1
        visible = true
        forceActiveFocus()
    }
    function close() { visible = false }
    function run(index) {
        const chosen = items[index]
        if (!chosen) return
        close()
        chosen.run()
    }
    function move(step) {
        if (items.length > 0) selected = selected < 0 ? (step > 0 ? 0 : items.length - 1) : (selected + step + items.length) % items.length
    }

    visible: false
    onActiveFocusChanged: if (!activeFocus) close()

    Item {
        focus: true
        Keys.onUpPressed: root.move(-1)
        Keys.onDownPressed: root.move(1)
        Keys.onReturnPressed: root.run(root.selected)
        Keys.onEnterPressed: root.run(root.selected)
        Keys.onEscapePressed: root.close()
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onPressed: root.close()
        onWheel: {}
    }
    Rectangle {
        x: Math.max(4, Math.min(root.width - width - 4, root.place.x))
        y: Math.max(4, Math.min(root.height - height - 4, root.place.y))
        width: Math.min(root.width - 8, Math.max(140, column.implicitWidth + 8))
        height: column.height + 8
        radius: 6
        color: Cerdr.theme.raised
        border { color: Cerdr.theme.border; width: 1 }

        Column {
            id: column
            x: 4; y: 4
            width: parent.width - 8
            Repeater {
                model: root.items
                Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "menuItem"
                    width: column.width
                    implicitWidth: label.implicitWidth + 20
                    height: 28
                    radius: 4
                    color: root.selected === index ? Cerdr.theme.accentBackground : "transparent"
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: root.selected = row.index
                        onClicked: root.run(row.index)
                    }
                    Text {
                        id: label
                        x: 10
                        width: parent.width - 20
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.text
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Cerdr.theme.textStrong
                        font.pixelSize: Cerdr.theme.fontSize
                    }
                }
            }
        }
    }
}
