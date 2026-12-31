import QtQuick
import Cerdr

// 正在使用的 layout 的参数，改了立即生效，界面不关。上下键选择，左右键改变
PopupBox {
    id: root
    property PopupMenu menu
    readonly property var layout: Cerdr.layouts.find(l => l.current) || null
    readonly property var options: Cerdr.layout.options
    readonly property bool changed: options.some(o => o.value !== o.default)
    readonly property alias keys: keys
    property int selected: 0  // 最后两个是下面的按钮
    signal closed()

    function set(option, value) {
        if (value !== option.value) Cerdr.call("layout.set", { name: option.id, value: String(value) })
    }
    function leave() {
        keys.forceActiveFocus()  // 正在输入的先生效
        closed()
    }
    function reset() {
        keys.forceActiveFocus()
        Cerdr.call("layout.reset")
    }
    function move(step) {
        let to = selected + step
        if (to === options.length && !changed) to += step  // 没有可以恢复的
        selected = Math.max(0, Math.min(options.length + 1, to))
        if (selected < options.length) list.positionViewAtIndex(selected, ListView.Contain)
    }
    function press() {
        if (selected < options.length) list.itemAtIndex(selected).press()
        else if (selected === options.length) reset()
        else leave()
    }
    function change(step) {
        if (selected < options.length) list.itemAtIndex(selected).move(step)
    }

    objectName: "layoutOptions"
    inCorner: true
    boxWidth: Math.min(400, width - 2 * edge)
    onPressedInside: keys.forceActiveFocus()
    onPressedOutside: leave()

    Item {
        id: keys
        objectName: "optionKeys"
        Keys.onUpPressed: root.move(-1)
        Keys.onDownPressed: root.move(1)
        Keys.onLeftPressed: root.change(-1)
        Keys.onRightPressed: root.change(1)
        Keys.onSpacePressed: root.press()
        Keys.onReturnPressed: root.press()
        Keys.onEnterPressed: root.press()
        Keys.onEscapePressed: root.leave()
    }
    Text {
        id: head
        width: parent.width
        leftPadding: 10; rightPadding: 10; topPadding: 6; bottomPadding: 8
        text: root.layout ? qsTr("“%1”的参数").arg(root.layout.title) : ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    ListView {
        id: list
        width: parent.width
        // 放不下时可以滚动
        height: Math.min(contentHeight, root.height - 24 - head.height - foot.height - (note.visible ? note.height : 0))
        clip: true
        spacing: items.spacing ?? 0
        boundsBehavior: Flickable.StopAtBounds
        model: root.options.length  // 只写个数：改变一个参数以后，各行不重建
        Look { id: items; part: "item" }
        delegate: OptionRow {
            required property int index
            objectName: "optionRow-" + option.id
            width: list.width
            option: root.options[index] || ({ id: "", type: "", description: "", value: "" })
            menu: root.menu
            selected: root.selected === index
            onChosen: value => {
                root.selected = index
                root.set(option, value)
            }
            onDone: keys.forceActiveFocus()
        }
    }
    PartText {
        id: note
        objectName: "ownTheme"
        visible: Cerdr.settings.theme !== undefined
        width: parent.width
        leftPadding: 10; rightPadding: 10; topPadding: 6; bottomPadding: 6
        look: root.box.look
        detail: true
        text: qsTr("你在 settings.json 中写了 theme，它比 layout 的优先，有些参数因此看不出变化。")
        wrapMode: Text.Wrap
    }
    Item {
        id: foot
        width: parent.width
        height: 44
        TextButton {
            objectName: "optionsReset"
            anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
            text: qsTr("恢复默认")
            enabled: root.changed
            chosen: enabled && root.selected === root.options.length
            onClicked: root.reset()
        }
        TextButton {
            objectName: "optionsDone"
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            text: qsTr("关闭")
            chosen: root.selected === root.options.length + 1
            onClicked: root.leave()
        }
    }
}
