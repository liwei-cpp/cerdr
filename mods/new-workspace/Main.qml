import QtQuick
import Cerdr

// 新建工作区：选择目录和要运行的程序。上下键选择程序，回车确定。
Panel {
    id: root
    objectName: "newWorkspace"

    // [{ name, command }]，command 为空表示 shell
    readonly property var programs: (Cerdr.settings.agents || [{ name: "Claude Code", command: "claude" }])
                                        .concat([{ name: qsTr("终端"), command: "" }])
    property int selected: 0
    property string problem: ""

    focusItem: field
    Component.onCompleted: {
        const current = Cerdr.workspaces.current
        field.text = input.folder || (current && current.folder) || "~"
    }

    function run(index) {
        selected = index
        Cerdr.workspaces.create({ command: programs[index].command, folder: field.text.trim() },
                                error => error ? problem = error : close())
    }

    Rectangle {
        anchors.fill: parent
        color: Cerdr.theme.background
    }
    MouseArea { anchors.fill: parent }  // 不让点击落到后面的界面上

    Column {
        anchors.centerIn: parent
        width: Math.min(520, parent.width - 48)
        spacing: 8

        Text { text: qsTr("目录"); color: Cerdr.theme.textDim; font.pixelSize: Cerdr.theme.fontSize }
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
                font.pixelSize: Cerdr.theme.fontSize
                clip: true
                Keys.onUpPressed: root.selected = (root.selected + root.programs.length - 1) % root.programs.length
                Keys.onDownPressed: root.selected = (root.selected + 1) % root.programs.length
                Keys.onEscapePressed: if (Cerdr.workspaces.count > 0) root.close()
                onAccepted: root.run(root.selected)
            }
        }
        // 已有工作区的目录，点击即可填入
        Flow {
            width: parent.width
            spacing: 6
            Repeater {
                model: Array.from(new Set(Cerdr.workspaces.order.map(w => w.folder)))
                           .filter(f => f && f !== field.text).slice(0, 6)
                Rectangle {
                    id: chip
                    required property string modelData
                    width: Math.min(chipText.implicitWidth + 16, 500)
                    height: 24
                    radius: 4
                    color: Cerdr.theme.raised
                    Text {
                        id: chipText
                        anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideLeft
                        textFormat: Text.PlainText
                        text: chip.modelData
                        color: Cerdr.theme.text
                        font.pixelSize: Cerdr.theme.smallFontSize
                    }
                    TapHandler { onTapped: field.text = chip.modelData }
                }
            }
        }

        Item { width: 1; height: 6 }
        Text { text: qsTr("运行"); color: Cerdr.theme.textDim; font.pixelSize: Cerdr.theme.fontSize }
        Repeater {
            model: root.programs
            Rectangle {
                id: choice
                required property var modelData
                required property int index
                width: parent.width
                height: 36
                radius: 4
                color: root.selected === index ? Cerdr.theme.accentBackground : hover.hovered ? Cerdr.theme.hover : "transparent"
                HoverHandler { id: hover }
                TapHandler { onTapped: root.run(choice.index) }
                Text {
                    anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    text: choice.modelData.name
                    color: Cerdr.theme.textStrong
                    font.pixelSize: Cerdr.theme.fontSize
                }
                Text {
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: root.selected === choice.index ? qsTr("回车") : choice.modelData.command
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
            }
        }
        Text {
            visible: root.problem !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: root.problem
            textFormat: Text.PlainText
            color: Cerdr.theme.error
            font.pixelSize: Cerdr.theme.fontSize
        }
    }
}
