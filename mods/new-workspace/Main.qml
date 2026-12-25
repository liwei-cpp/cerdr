import QtQuick
import Cerdr

// 新建菜单：选择要运行的程序。目录默认与当前终端相同，按 Tab 可以修改。
Panel {
    id: root
    objectName: "newWorkspace"

    // [{ name, command }]，command 为空表示 shell
    readonly property var programs: (Cerdr.settings.agents || [{ name: "Claude Code", command: "claude" }])
                                        .concat([{ name: qsTr("终端"), command: "" }])
    readonly property bool canClose: Cerdr.workspaces.count > 0
    property int selected: 0
    property string folder: "~"
    property bool editing: false  // 正在修改目录
    property bool busy: false
    property string problem: ""

    focusItem: editing ? field : menu
    Component.onCompleted: {
        const current = Cerdr.workspaces.current
        folder = input.folder || (current && current.folder) || "~"
    }

    function move(step) { selected = (selected + step + programs.length) % programs.length }
    function edit(text) {
        editing = true
        field.text = text
        field.forceActiveFocus()
        field.selectAll()
    }
    function run(index) {
        if (busy) return
        selected = index
        busy = true
        const where = editing ? field.text.trim() : folder
        Cerdr.workspaces.create({ command: programs[index].command, folder: where }, error => {
            busy = false
            if (!error) return close()
            problem = error
            if (!editing) edit(where)
        })
    }

    Rectangle {
        anchors.fill: parent
        color: root.canClose ? Qt.alpha(Cerdr.theme.background, 0.6) : Cerdr.theme.background
    }
    MouseArea {  // 点击菜单以外的地方关闭，并且不让点击落到后面的界面上
        anchors.fill: parent
        onClicked: if (root.canClose) root.close()
        onWheel: {}
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 48)
        height: content.height + 16
        radius: 8
        color: Cerdr.theme.sidebar
        border { color: Cerdr.theme.border; width: 1 }
        MouseArea { anchors.fill: parent }

        Item {
            id: menu
            Keys.onPressed: e => {
                const number = e.key - Qt.Key_1
                e.accepted = true
                if (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) e.accepted = false
                else if (e.key === Qt.Key_Up) root.move(-1)
                else if (e.key === Qt.Key_Down) root.move(1)
                else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) root.run(root.selected)
                else if (number >= 0 && number < Math.min(9, root.programs.length)) root.run(number)
                else if (e.key === Qt.Key_Tab) root.edit(root.folder)
                else if (e.key === Qt.Key_Escape && root.canClose) root.close()
                else e.accepted = false
            }
        }

        Column {
            id: content
            x: 8; y: 8
            width: parent.width - 16

            Repeater {
                model: root.programs
                Rectangle {
                    id: choice
                    required property var modelData
                    required property int index
                    objectName: "program"
                    width: content.width
                    height: 36
                    radius: 4
                    color: root.selected === index ? Cerdr.theme.accentBackground : hover.hovered ? Cerdr.theme.hover : "transparent"
                    HoverHandler { id: hover }
                    TapHandler { onTapped: root.run(choice.index) }
                    Text {
                        anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                        text: choice.modelData.name
                        textFormat: Text.PlainText
                        color: Cerdr.theme.textStrong
                        font.pixelSize: Cerdr.theme.fontSize
                    }
                    Text {
                        visible: choice.index < 9
                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: choice.index + 1
                        color: Cerdr.theme.textDim
                        font.pixelSize: Cerdr.theme.smallFontSize
                    }
                }
            }

            Item { width: 1; height: 8 }
            Rectangle { width: parent.width; height: 1; color: Cerdr.theme.border }

            // 目录：平时只显示，点击或按 Tab 后可以修改
            Item {
                visible: !root.editing
                width: parent.width
                height: 34
                TapHandler { onTapped: root.edit(root.folder) }
                Text {
                    objectName: "place"
                    anchors { left: parent.left; leftMargin: 12; right: hint.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: qsTr("在 %1").arg(Cerdr.shortPath(root.folder))
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: Cerdr.theme.text
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
                Text {
                    id: hint
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: qsTr("换目录  Tab")
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
            }
            Column {
                visible: root.editing
                width: parent.width
                topPadding: 8
                spacing: 6
                Rectangle {
                    width: parent.width
                    height: 34
                    radius: 4
                    color: Cerdr.theme.input
                    border { color: Cerdr.theme.accent; width: 1 }
                    TextInput {
                        id: field
                        objectName: "folder"
                        anchors { fill: parent; leftMargin: 10; rightMargin: 10 }
                        verticalAlignment: TextInput.AlignVCenter
                        color: Cerdr.theme.textStrong
                        selectionColor: Cerdr.theme.accentBackground
                        font.pixelSize: Cerdr.theme.fontSize
                        clip: true
                        Keys.onUpPressed: root.move(-1)
                        Keys.onDownPressed: root.move(1)
                        Keys.onEscapePressed: {  // 放弃修改，回到菜单
                            root.problem = ""
                            root.editing = false
                        }
                        onAccepted: root.run(root.selected)
                    }
                }
                // 其它项目的目录，点击即可填入
                Repeater {
                    model: Array.from(new Set(Cerdr.workspaces.order.map(w => w.project)))
                               .filter(f => f && f !== field.text).slice(0, 6)
                    Rectangle {
                        id: other
                        required property string modelData
                        width: content.width
                        height: 26
                        radius: 4
                        color: over.hovered ? Cerdr.theme.hover : "transparent"
                        HoverHandler { id: over }
                        TapHandler { onTapped: { field.text = other.modelData; field.forceActiveFocus() } }
                        Text {
                            anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                            text: Cerdr.shortPath(other.modelData)
                            color: Cerdr.theme.text
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                    }
                }
            }
            Text {
                visible: root.problem !== ""
                width: parent.width
                padding: 8
                wrapMode: Text.Wrap
                text: root.problem
                textFormat: Text.PlainText
                color: Cerdr.theme.error
                font.pixelSize: Cerdr.theme.fontSize
            }
        }
    }
}
