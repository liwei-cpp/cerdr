import QtQuick
import Cerdr

// 列出能打开的全部 mod，后面是切换 layout、调整样式和快捷键的列表；用户调整过面板的摆放时，还可以恢复或另存。
// 输入文字可以筛选，上下键选择，回车执行。
Panel {
    id: root
    objectName: "modMenu"

    readonly property Workspace workspace: Cerdr.workspaces.current
    property bool naming: false  // 正在输入新 layout 的名称
    readonly property string wanted: field.text.trim().toLowerCase()
    readonly property var found: naming ? [] : Cerdr.mods.filter(m => (m.title + " " + m.id).toLowerCase().includes(wanted))
    // 排在 mod 的后面
    readonly property var actions: naming ? [] : [
        { id: "choose", title: qsTr("切换 layout…"), on: true },
        { id: "styles", title: qsTr("调整 mod 的样式…"), on: true },
        { id: "restore", title: qsTr("恢复原来的摆放"), on: Cerdr.layout.adjusted || (workspace !== null && workspace.adjusted) },
        { id: "save", title: qsTr("另存为新的 layout…"), on: Cerdr.layout.adjusted },
        { id: "help", title: qsTr("说明和快捷键"), on: true, keys: Cerdr.shortcuts["help.show"] || "" }
    ].filter(a => a.on && a.title.toLowerCase().includes(wanted))
    property int selected: 0

    focusItem: field
    onFoundChanged: selected = 0
    onSelectedChanged: if (selected < found.length) list.positionViewAtIndex(selected, ListView.Contain)

    function run(index) {
        if (naming) {
            if (field.text.trim() === "") return
            const name = field.text.trim()
            close()
            return Cerdr.call("layout.save", { name: name })
        }
        const mod = found[index], action = actions[index - found.length]
        if (action && action.id === "save") {
            field.text = ""
            naming = true
            return
        }
        if (!mod && !action) return
        close()
        if (mod) Cerdr.open(mod.id)
        else Cerdr.call({ styles: "style.adjust", help: "help.show" }[action.id] || "layout." + action.id)
    }
    // 右边的说明，即选择它以后会怎样。没有打开时不写
    function note(mod) {
        const panels = workspace ? workspace.panels.items : []
        const count = panels.filter(p => p.mod === mod.id).length
        if (mod.multiple) return count ? qsTr("再开一个（已有 %1 个）").arg(count) : ""
        if (count) return qsTr("已打开")
        const panel = Cerdr.panelFor(mod.id), other = panel && Cerdr.mods.find(m => m.id === panel.mod)
        return other ? qsTr("代替“%1”").arg(other.title) : ""
    }

    MouseArea {  // 点击菜单以外的地方关闭
        anchors.fill: parent
        onClicked: root.close()
        onWheel: {}
    }
    Part {
        name: "popup"
        anchors { right: parent.right; top: parent.top; margins: 6 }
        width: Math.min(320, parent.width - 12)
        height: Math.min(content.height + 12, parent.height - 12)
        corner: 8
        fill: Cerdr.theme.popup
        lineWidth: 1
        clip: look.shadow === undefined  // 阴影在它的外面
        MouseArea { anchors.fill: parent }

        Column {
            id: content
            x: 6; y: 6
            width: parent.width - 12

            InputField {
                id: field
                objectName: "modFilter"
                width: parent.width
                height: 32
                hint: root.naming ? qsTr("新 layout 的名称") : qsTr("查找 mod")
                Keys.onUpPressed: root.selected = Math.max(0, root.selected - 1)
                Keys.onDownPressed: root.selected = Math.min(root.found.length + root.actions.length - 1, root.selected + 1)
                Keys.onEscapePressed: root.close()
                onAccepted: root.run(root.selected)
            }
            Item { width: 1; height: 4 }
            ListView {
                id: list
                width: parent.width
                height: Math.min(root.found.length * step, root.height - 60 - extra.height)  // 放不下时可以滚动
                readonly property real step: (items.height ?? 34) + spacing
                spacing: items.spacing ?? 0
                Look { id: items; part: "item" }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.found
                delegate: ListRow {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "mod-" + modelData.id
                    width: list.width
                    selected: root.selected === index
                    TapHandler { onTapped: root.run(row.index) }
                    Item {
                        id: icon
                        x: 10
                        width: 16; height: parent.height
                        Icon {
                            anchors.centerIn: parent
                            source: row.modelData.icon
                            color: row.look.text ?? Cerdr.theme.icon
                        }
                        PartText {
                            look: row.look
                            ink: Cerdr.theme.textDim
                            visible: row.modelData.icon.toString() === ""
                            anchors.centerIn: parent
                            text: row.modelData.title.slice(0, 1)
                        }
                    }
                    PartText {
                        look: row.look
                        anchors { left: icon.right; leftMargin: 10; right: state.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: row.modelData.title
                        elide: Text.ElideRight
                    }
                    PartText {
                        look: row.look
                        detail: true
                        id: state
                        objectName: "note-" + row.modelData.id
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: root.note(row.modelData)
                    }
                }
            }
            Column {
                id: extra
                width: parent.width
                spacing: list.spacing
                Rectangle {
                    visible: root.actions.length > 0 && root.found.length > 0
                    width: parent.width
                    height: 1
                    color: Cerdr.theme.border
                }
                Repeater {
                    model: root.actions
                    ListRow {
                        id: action
                        required property var modelData
                        required property int index
                        readonly property int place: root.found.length + index
                        objectName: "layout-" + modelData.id
                        width: extra.width
                        selected: root.selected === place
                        TapHandler { onTapped: root.run(action.place) }
                        PartText {
                            look: action.look
                            anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                            text: action.modelData.title
                        }
                        PartText {
                            look: action.look
                            detail: true
                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                            text: action.modelData.keys || ""
                        }
                    }
                }
            }
            Text {
                visible: root.found.length + root.actions.length === 0
                width: parent.width
                wrapMode: Text.Wrap
                padding: 10
                text: root.naming ? qsTr("按回车保存。以后使用新的 layout，原来的恢复成没有调整过的样子。") : qsTr("没有找到")
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.fontSize
            }
        }
    }
}
