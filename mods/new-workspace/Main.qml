import QtQuick
import Cerdr

// 新建菜单：选择要运行的程序，或者作为主体的 mod。目录默认与当前终端相同，按 Tab 可以修改。
// 菜单里只有用户指定的几项，其余的 mod 在“更多…”中查找。
Panel {
    id: root
    objectName: "newWorkspace"

    // 由用户的 settings.json 决定，每项有 title，以及 command 或 mod；都没有时打开 shell
    readonly property var choices: Cerdr.settings.newMenu
    readonly property bool canClose: Cerdr.workspaces.count > 0
    property bool more: false  // 正在从全部 mod 中选择
    // 整个窗口共用的 mod 不能作为工作区的主体
    readonly property var mods: Cerdr.mods.filter(m => m.scope !== "window")
    readonly property var rows: {
        if (!more) return choices.concat([{ title: qsTr("更多…"), more: true }])
        const wanted = filter.text.trim().toLowerCase()
        return mods.filter(m => (m.title + " " + m.id).toLowerCase().includes(wanted))
    }
    property int selected: 0
    property string folder: "~"
    property bool editing: false  // 正在修改目录
    property bool busy: false
    property string problem: ""

    focusItem: editing ? field : more ? filter : menu
    onRowsChanged: selected = 0
    onSelectedChanged: list.positionViewAtIndex(selected, ListView.Contain)
    Component.onCompleted: {
        const current = Cerdr.workspaces.current
        folder = input.folder || (current && current.folder) || "~"
    }

    function move(step) { if (rows.length > 0) selected = (selected + step + rows.length) % rows.length }
    function showMore(on) {
        filter.text = ""
        more = on
        if (!on) selected = rows.length - 1
        focusItem.forceActiveFocus()
    }
    function edit(text) {
        editing = true
        field.text = text
        field.forceActiveFocus()
        field.selectAll()
    }
    function run(index) {
        const row = rows[index]
        if (busy || !row) return
        if (row.more) return showMore(true)
        selected = index
        busy = true
        const where = editing ? field.text.trim() : folder
        Cerdr.workspaces.create(Object.assign({}, more ? { mod: row.id } : row, { folder: where }), error => {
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
                else if (number >= 0 && number < Math.min(9, root.choices.length)) root.run(number)
                else if (e.key === Qt.Key_Tab) root.edit(root.folder)
                else if (e.key === Qt.Key_Escape && root.canClose) root.close()
                else e.accepted = false
            }
        }

        Column {
            id: content
            x: 8; y: 8
            width: parent.width - 16

            Rectangle {
                visible: root.more
                width: parent.width
                height: 34
                radius: 4
                color: Cerdr.theme.input
                TextInput {
                    id: filter
                    objectName: "newFilter"
                    anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                    verticalAlignment: TextInput.AlignVCenter
                    color: Cerdr.theme.textStrong
                    selectionColor: Cerdr.theme.accentBackground
                    font.pixelSize: Cerdr.theme.fontSize
                    clip: true
                    Keys.onUpPressed: root.move(-1)
                    Keys.onDownPressed: root.move(1)
                    Keys.onTabPressed: root.edit(root.folder)
                    Keys.onEscapePressed: root.showMore(false)
                    onAccepted: root.run(root.selected)
                }
                Text {
                    visible: filter.text === "" && filter.preeditText === ""
                    anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    text: qsTr("查找 mod")
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.fontSize
                }
            }
            Item { visible: root.more; width: 1; height: 4 }
            ListView {
                id: list
                width: parent.width
                // 筛选时高度不变，菜单不会跳动；放不下时可以滚动
                height: Math.min((root.more ? root.mods.length : root.rows.length) * 36,
                                 Math.max(108, root.height - (root.editing ? 360 : 180)))
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.rows
                Text {
                    visible: root.rows.length === 0
                    x: 12
                    height: 36
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("没有找到")
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.fontSize
                }
                delegate: Rectangle {
                    id: choice
                    required property var modelData
                    required property int index
                    objectName: root.more ? "new-" + modelData.id : "program"
                    width: list.width
                    height: 36
                    radius: 4
                    color: root.selected === index ? Cerdr.theme.accentBackground : hover.hovered ? Cerdr.theme.hover : "transparent"
                    HoverHandler { id: hover }
                    TapHandler { onTapped: root.run(choice.index) }
                    Item {
                        id: icon
                        visible: root.more
                        x: 12
                        width: visible ? 26 : 0
                        height: parent.height
                        Image {
                            anchors.verticalCenter: parent.verticalCenter
                            source: choice.modelData.icon || ""
                            sourceSize: Qt.size(16, 16)
                        }
                        Text {
                            visible: !choice.modelData.icon || choice.modelData.icon.toString() === ""
                            width: 16
                            anchors.verticalCenter: parent.verticalCenter
                            horizontalAlignment: Text.AlignHCenter
                            text: choice.modelData.title.slice(0, 1)
                            textFormat: Text.PlainText
                            color: Cerdr.theme.textDim
                            font.pixelSize: Cerdr.theme.fontSize
                        }
                    }
                    Text {
                        anchors { left: icon.right; right: number.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: choice.modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: choice.modelData.more ? Cerdr.theme.text : Cerdr.theme.textStrong
                        font.pixelSize: Cerdr.theme.fontSize
                    }
                    Text {
                        id: number
                        visible: !root.more && !choice.modelData.more && choice.index < 9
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
