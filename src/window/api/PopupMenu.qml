import QtQuick
import Cerdr

// 右键菜单和下拉列表。放在 mod 的最上层并充满它，平时隐藏；用 open 或 openBelow 打开。放不下时可以滚动，
// 比面板宽时显示到面板外面。选了一项、点击别处、按 Esc 或者转到别的面板时关闭
Outside {
    id: root

    property var items: []  // 每项有 text 和 run，还可以有 checked：是不是正在用的，写了时前面留出打勾的位置
    property int selected: -1
    property point place  // 右键点击的位置
    property bool leftward: false  // 从那里向左展开
    property var pointer: null  // 鼠标在各项上面时的位置
    // 下拉列表不盖住按钮，除非下面几乎没有地方
    readonly property real room: leftward && height - place.y - 4 > 160 ? height - place.y - 4 : height - 8
    readonly property real widest: {  // 最长的一项要多宽
        let all = 0
        for (let i = 0; i < rows.count; ++i) all = Math.max(all, rows.itemAt(i)?.implicitWidth ?? 0)
        return all
    }
    readonly property real boxWidth: Math.max(140, widest + 8)
    readonly property bool marked: items.some(i => i.checked !== undefined)

    // at 是相对于 item 的位置，放不下时向里移动
    function open(item, at, list) {
        items = list
        moveOut(boxWidth > home.width - 8)
        place = mapFromItem(item, at.x, at.y)
        selected = -1
        leftward = false
        pointer = null
        visible = true
        forceActiveFocus()
    }
    // 在 item 的下面展开，右边对齐，从打勾的一项开始选
    function openBelow(item, list) {
        open(item, Qt.point(item.width, item.height + 2), list)
        leftward = true
        choose(list.findIndex(i => i.checked))
    }
    function choose(index) {
        selected = index
        column.forceLayout()  // 刚打开时各行还没有排好，都在最上面
        const row = rows.itemAt(index)
        if (row) view.contentY = Math.max(row.y + row.height - view.height, Math.min(view.contentY, row.y))
    }
    function close() { visible = false }
    // 鼠标真的移动了才换成它下面的一项：列表展开或者滚动到鼠标下面不算，否则会与键盘争
    function pointAt(index, at) {
        const moved = pointer !== null && (at.x !== pointer.x || at.y !== pointer.y)
        pointer = at
        if (moved) selected = index
    }
    function run(index) {
        const chosen = items[index]
        if (!chosen) return
        close()
        chosen.run()
    }
    function move(step) {
        if (items.length > 0) choose(selected < 0 ? (step > 0 ? 0 : items.length - 1) : (selected + step + items.length) % items.length)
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
    Part {
        name: "menu"
        x: Math.max(4, Math.min(root.width - width - 4, root.place.x - (root.leftward ? width : 0)))
        y: Math.max(4, Math.min(root.height - height - 4, root.place.y))
        width: Math.min(root.width - 8, root.boxWidth)
        height: Math.min(root.room, column.height + 8)
        corner: 6
        fill: Cerdr.theme.raised
        lineWidth: 1

        Flickable {
            id: view
            objectName: "menuView"
            x: 4; y: 4
            width: parent.width - 8
            height: parent.height - 8
            contentHeight: column.height
            clip: interactive
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: column
                width: view.width
                Repeater {
                    id: rows
                    model: root.items
                    Part {
                        id: row
                        required property var modelData
                        required property int index
                        objectName: "menuItem"
                        width: column.width
                        implicitWidth: label.x + label.implicitWidth + 10
                        height: look.height ?? 28
                        name: "item"
                        selected: root.selected === index
                        corner: 4
                        fill: selected ? Cerdr.theme.accentBackground : "transparent"
                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            onEntered: root.pointAt(row.index, mapToItem(root, mouseX, mouseY))
                            onPositionChanged: e => root.pointAt(row.index, mapToItem(root, e.x, e.y))
                            onClicked: root.run(row.index)
                        }
                        PartText {
                            look: row.look
                            visible: row.modelData.checked === true
                            x: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: "✓"
                        }
                        PartText {
                            id: label
                            look: row.look
                            x: root.marked ? 30 : 10
                            width: parent.width - x - 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.text
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
        Rectangle {  // 还有没显示的内容时，说明现在看到哪里
            visible: view.interactive
            anchors { right: parent.right; rightMargin: 2 }
            y: 4 + view.visibleArea.yPosition * view.height
            width: 3
            height: view.visibleArea.heightRatio * view.height
            radius: 1.5
            color: Cerdr.theme.textDim
            opacity: 0.6
        }
    }
}
