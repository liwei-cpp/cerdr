import QtQuick
import Cerdr

// 新建菜单：选择要运行的程序，或者作为主体的 mod。目录默认与当前终端相同，按 Tab 可以修改。
// 菜单里只有用户指定的几项，其余的 mod 在“更多…”中查找。目录在 git 仓库中时，可以选择新建一个 worktree。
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
    readonly property string where: editing ? field.text.trim() : folder
    property var git: null        // where 在 git 仓库中的位置，还没有得到时为空
    property bool worktree: false  // 新建一个 worktree
    readonly property bool offered: git ? git.repo !== "" : worktree
    property bool naming: false   // 正在填写分支名
    property bool busy: false
    property string problem: ""

    focusItem: naming ? branch : editing ? field : more ? filter : menu
    onRowsChanged: selected = 0
    onSelectedChanged: list.positionViewAtIndex(selected, ListView.Contain)
    Component.onCompleted: {
        const current = Cerdr.workspaces.current
        folder = input.folder || (current && current.folder) || "~"
        if (input.worktree) useWorktree(true)
        look()
    }
    onWhereChanged: {
        git = null
        pause.restart()
    }

    Timer {  // 等用户停下来再查看
        id: pause
        interval: 250
        onTriggered: root.look()
    }
    function look() {
        const asked = where
        Cerdr.worktrees.look(asked, r => { if (root && asked === root.where) git = r.error ? { repo: "" } : r })
    }
    function useWorktree(on) {
        problem = ""
        worktree = naming = on
        focusItem.forceActiveFocus()
    }

    function move(step) { if (rows.length > 0) selected = (selected + step + rows.length) % rows.length }
    function showMore(on) {
        filter.text = ""
        more = on
        naming = false
        if (!on) selected = rows.length - 1
        focusItem.forceActiveFocus()
    }
    function edit(text) {
        field.text = text
        editing = true
        naming = false
        field.forceActiveFocus()
        field.selectAll()
    }
    function run(index) {
        const row = rows[index]
        if (busy || !row) return
        if (row.more) return showMore(true)
        selected = index
        busy = true
        problem = ""
        const what = Object.assign({}, more ? { mod: row.id } : row, { folder: where })
        if (worktree && offered) what.worktree = { branch: branch.text.trim() }
        Cerdr.workspaces.create(what, r => {
            busy = false
            if (!r.error) return close()
            problem = r.error
            if (what.worktree) naming = true
            else if (!editing) edit(where)
            focusItem.forceActiveFocus()
        })
    }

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
            else if (e.key === Qt.Key_W && root.offered) root.useWorktree(!root.worktree)
            else if (e.key === Qt.Key_Escape && root.canClose) root.close()
            else e.accepted = false
        }
    }

    PopupBox {
        anchors.fill: parent
        shade: root.canClose ? Qt.alpha(Cerdr.theme.background, 0.6) : Cerdr.theme.background
        boxWidth: Math.min(420, width - 48)
        padding: 8
        onPressedOutside: if (root.canClose) root.close()

        InputField {
            id: filter
            objectName: "newFilter"
            visible: root.more
            width: parent.width
            padding: 12
            hint: qsTr("查找 mod")
            Keys.onUpPressed: root.move(-1)
            Keys.onDownPressed: root.move(1)
            Keys.onTabPressed: root.edit(root.folder)
            Keys.onEscapePressed: root.showMore(false)
            onActiveFocusChanged: if (activeFocus) root.naming = false
            onAccepted: root.run(root.selected)
        }
        Item { visible: root.more; width: 1; height: 4 }
        ListView {
            id: list
            width: parent.width
            // 筛选时高度不变，菜单不会跳动；放不下时可以滚动
            height: Math.min((root.more ? root.mods.length : root.rows.length) * 36,
                             Math.max(108, root.height - (root.editing ? 360 : 180) - (root.offered ? 40 : 0) - (root.worktree ? 70 : 0)))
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
            InputField {
                id: field
                objectName: "folder"
                width: parent.width
                border { color: Cerdr.theme.accent; width: 1 }
                Keys.onUpPressed: root.move(-1)
                Keys.onDownPressed: root.move(1)
                Keys.onEscapePressed: {  // 放弃修改，回到菜单
                    root.problem = ""
                    root.editing = false
                }
                onActiveFocusChanged: if (activeFocus) root.naming = false
                onAccepted: root.run(root.selected)
            }
            // 其它项目的目录，点击即可填入
            Repeater {
                model: Array.from(new Set(Cerdr.workspaces.order.map(w => w.project)))
                           .filter(f => f && f !== field.text).slice(0, 6)
                Rectangle {
                    id: other
                    required property string modelData
                    width: parent.width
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

        // 直接使用这个目录，还是新建一个 worktree
        Item {
            visible: root.offered
            width: parent.width
            height: 40
            Row {
                x: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Repeater {
                    model: [{ text: qsTr("直接使用"), on: false }, { text: qsTr("新的 worktree"), on: true }]
                    Rectangle {
                        id: option
                        required property var modelData
                        readonly property bool chosen: modelData.on === root.worktree
                        objectName: modelData.on ? "newWorktree" : "useFolder"
                        width: optionText.implicitWidth + 16
                        height: 24
                        radius: 4
                        color: chosen ? Cerdr.theme.selected : pointer.hovered ? Cerdr.theme.hover : "transparent"
                        HoverHandler { id: pointer }
                        TapHandler { onTapped: root.useWorktree(option.modelData.on) }
                        Text {
                            id: optionText
                            anchors.centerIn: parent
                            text: option.modelData.text
                            color: option.chosen ? Cerdr.theme.textStrong : Cerdr.theme.textDim
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                    }
                }
            }
            Text {
                visible: root.focusItem === menu
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                text: qsTr("切换  W")
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
        }
        Column {
            visible: root.offered && root.worktree
            width: parent.width
            spacing: 6
            bottomPadding: 4
            InputField {
                id: branch
                objectName: "branch"
                width: parent.width
                hint: qsTr("分支名，空着时自动取名")
                border { color: Cerdr.theme.accent; width: activeFocus ? 1 : 0 }
                Keys.onUpPressed: root.move(-1)
                Keys.onDownPressed: root.move(1)
                Keys.onTabPressed: root.edit(root.where)
                Keys.onEscapePressed: root.useWorktree(false)
                onActiveFocusChanged: if (activeFocus) root.naming = true
                onAccepted: root.run(root.selected)
            }
            Text {
                objectName: "worktreeNote"
                width: parent.width
                leftPadding: 12
                rightPadding: 12
                wrapMode: Text.Wrap
                text: root.busy ? qsTr("正在新建…") : !root.git || !root.git.repo ? ""
                    : qsTr("从 %1 现在的提交开始。").arg(root.git.branch)
                      + (root.git.changes > 0 ? qsTr("%1 处还没有提交的改动不会带过去。").arg(root.git.changes) : "")
                textFormat: Text.PlainText
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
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
