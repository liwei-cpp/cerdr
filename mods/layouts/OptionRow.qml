import QtQuick
import Cerdr

// layout 的一个参数：左边是名称，右边是改变它的控件，随种类不同
ListRow {
    id: root
    property var option  // 见 Cerdr.layout.options
    property PopupMenu menu
    readonly property string type: option.type
    readonly property var values: option.values || []
    signal chosen(var value)
    signal done()  // 输入完了，键盘交还给列表

    size: Math.max(34, Cerdr.theme.fontSize * 2 + 6)
    fill: selected ? Cerdr.theme.selected : hovered ? Cerdr.theme.hover : "transparent"  // 不用强调色，否则看不出几项中选的是哪个

    function pick(value) {
        done()  // 别处正在输入的先生效
        chosen(value)
    }
    // 左右键。字体和颜色没有次序，不改变
    function move(step) {
        if (type === "bool") chosen(!option.value)
        else if (values.length > 0) chosen(values[Math.max(0, Math.min(values.length - 1, values.indexOf(option.value) + step))])
        else if (slider.visible) chosen(slider.near(option.value + step * slider.step))
    }
    // 回车和空格
    function press() {
        if (type === "bool") pick(!option.value)
        else if (values.length > 0) chosen(values[(values.indexOf(option.value) + 1) % values.length])
        else if (type === "font") openMenu()
        else if (slider.visible) slider.edit()
        else if (type === "color") {
            color.forceActiveFocus()
            color.selectAll()
        }
    }
    function openMenu() {
        done()
        const at = values.length > 0 ? values.map((v, i) => ({ value: v, text: option.texts[i] })) : fonts()
        menu.openBelow(button, at.map(v => ({ text: v.text, checked: v.value === option.value, run: () => root.chosen(v.value) })))
    }
    // 现在的可能不是一种字体的名称，例如 monospace
    function fonts() {
        const all = Cerdr.fonts(option.fixed === true)
        return (all.includes(option.value) ? all : [option.value].concat(all)).map(name => ({ value: name, text: name }))
    }

    MouseArea {  // 开关点整行都可以
        anchors.fill: parent
        enabled: root.type === "bool"
        visible: enabled
        onClicked: root.press()
    }
    PartText {
        look: root.look
        anchors { left: parent.left; leftMargin: 10; right: side.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
        text: root.option.description
        elide: Text.ElideRight
    }
    Row {
        id: side
        // 几项放得下时都列出来，放不下时用下拉列表
        readonly property bool wide: root.values.length > 0 && row.implicitWidth <= root.width * 0.55
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }

        CheckMark {
            objectName: "optionCheck"
            anchors.verticalCenter: parent.verticalCenter
            visible: root.type === "bool"
            checked: root.option.value === true
        }
        ChoiceRow {
            id: row
            anchors.verticalCenter: parent.verticalCenter
            visible: side.wide
            options: root.values.map((v, i) => ({ value: v, text: root.option.texts[i], name: "option-" + root.option.id + "-" + i }))
            value: root.option.value
            onChosen: value => root.pick(value)
        }
        TextButton {
            id: button
            objectName: "optionButton"
            readonly property int at: root.values.indexOf(root.option.value)
            anchors.verticalCenter: parent.verticalCenter
            visible: root.type === "font" || (root.values.length > 0 && !side.wide)
            width: Math.min(implicitWidth, root.width * 0.55)
            clip: true
            text: (at < 0 ? root.option.value : root.option.texts[at]) + "  ▾"
            onClicked: root.openMenu()
        }
        Slider {
            id: slider
            anchors.verticalCenter: parent.verticalCenter
            visible: root.type === "int" || root.type === "number"
            from: visible ? root.option.min : 0
            to: visible ? root.option.max : 1
            value: visible ? root.option.value : 0
            whole: root.type === "int"
            implicitHeight: root.height - 8
            onChosen: value => root.chosen(value)
            onDone: root.done()
        }
        Row {
            visible: root.type === "color"
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Rectangle {
                objectName: "optionColor"
                readonly property string now: root.type === "color" ? root.option.value : "#000000"
                anchors.verticalCenter: parent.verticalCenter
                width: 20; height: 20; radius: 3
                color: now.length === 9 ? "#" + now.slice(7) + now.slice(1, 7) : now  // Qt 把透明度写在前面
                border { width: 1; color: Cerdr.theme.border }
            }
            ValueField {
                id: color
                objectName: "optionField"
                width: Cerdr.theme.fontSize * 6 + 20
                height: root.height - 8
                now: root.type === "color" ? root.option.value : ""
                read: text => /^#([0-9a-f]{6}|[0-9a-f]{8})$/i.test(text.trim()) ? text.trim().toLowerCase() : ""
                onChosen: value => root.chosen(value)
                onDone: root.done()
            }
        }
    }
}
