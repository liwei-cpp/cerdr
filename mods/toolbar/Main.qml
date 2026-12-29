import QtQuick
import Cerdr

// 工具栏：左边是当前的工作区，右边是打开各个 mod 的按钮。按钮的内容和顺序由 cerdr 决定。
Panel {
    id: root
    background: bar.look.fill === undefined ? Cerdr.theme.sidebar : "transparent"

    readonly property Workspace workspace: Cerdr.workspaces.current
    // 一个功能只有一个按钮：已经打开时是正在显示它的 mod，否则是下次会使用的
    readonly property var buttons: Cerdr.toolbar.map(b => {
        const panel = workspace && b.function && !b.multiple ? workspace.panels.items.find(p => p.function === b.function) : null
        const mod = panel && panel.mod !== b.mod ? Cerdr.mods.find(m => m.id === panel.mod) : null
        if (!mod) return b
        const usual = Cerdr.mods.find(m => m.id === b.mod), given = !usual || String(b.icon) !== String(usual.icon)
        return { mod: mod.id, function: b.function, title: mod.title, multiple: mod.multiple, icon: given ? b.icon : mod.icon }
    })
    // 已经打开、但没有固定按钮的，例如点击文件名打开的。排在左边，其余按钮的位置不变
    readonly property var others: {
        const open = workspace ? workspace.openMods : [], fixed = buttons.map(b => b.mod)
        return Cerdr.mods.filter(m => !m.multiple && open.includes(m.id) && !fixed.includes(m.id))
    }

    component Button: IconButton {
        id: button
        property string hint
        iconSize: root.options.iconSize
        around: bar.look
        onMouseOverChanged: if (mouseOver) root.pointed = button
                            else if (root.pointed === button) root.pointed = null
        Component.onDestruction: if (root.pointed === button) root.pointed = null
    }

    property var pointed: null  // 鼠标所在的按钮

    Part {
        id: bar
        name: "bar"
        anchors.fill: parent
    }
    PartText {
        look: bar.look
        detail: true
        objectName: "location"
        visible: root.options.location
        anchors { left: parent.left; leftMargin: bar.look.padding ?? 12; right: note.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        // 没有起名的工作区用分支或者目录作名字，后面已经有了
        readonly property string name: {
            const w = root.workspace
            return !w || [w.branch, Cerdr.shortPath(w.folder).split("/").pop() || "/"].includes(w.label) ? "" : w.label
        }
        text: !root.workspace ? ""
              : [name, Cerdr.shortPath(root.workspace.folder), root.workspace.branch].filter(s => s).join("  ·  ")
        elide: Text.ElideRight
    }
    PartText {
        id: note
        look: bar.look
        size: Cerdr.theme.smallFontSize
        ink: Cerdr.theme.text
        objectName: "buttonHint"
        anchors { right: row.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
        text: root.pointed ? root.pointed.hint : ""
    }
    Row {
        id: row
        anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        spacing: 2
        Repeater {
            model: root.others.map(m => ({ mod: m.id, function: "", title: m.title, icon: m.icon, multiple: false }))
                       .concat(root.buttons)
            Button {
                required property var modelData
                objectName: "button-" + modelData.mod
                icon: modelData.icon
                label: modelData.title.slice(0, 1)
                hint: modelData.title
                selected: !modelData.multiple && root.workspace !== null && root.workspace.openMods.includes(modelData.mod)
                onClicked: Cerdr.toggle(modelData.mod, modelData.function)
            }
        }
        Button {
            objectName: "button-more"
            label: "⋯"
            hint: [qsTr("全部 mod"), Cerdr.shortcuts["mod.menu"]].filter(s => s).join("  ")
            onClicked: Cerdr.call("mod.menu")
        }
    }
}
