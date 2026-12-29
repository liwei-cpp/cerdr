import QtQuick
import Cerdr

// 工具栏：左边是当前的工作区，右边是打开各个 mod 的按钮。按钮的内容和顺序由 cerdr 决定。
Panel {
    id: root
    background: Cerdr.theme.sidebar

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

    component Button: Rectangle {
        id: button
        property string label
        property string hint
        property url icon
        property bool open: false
        signal pressed

        width: root.options.iconSize + 14
        height: root.options.iconSize + 10
        radius: 4
        color: open ? Cerdr.theme.accentBackground : area.hovered ? Cerdr.theme.raised : "transparent"
        HoverHandler {
            id: area
            onHoveredChanged: if (hovered) root.pointed = button
                              else if (root.pointed === button) root.pointed = null
        }
        Component.onDestruction: if (root.pointed === button) root.pointed = null
        TapHandler { onTapped: button.pressed() }
        Icon {
            anchors.centerIn: parent
            width: root.options.iconSize
            height: width
            source: button.icon
        }
        Text {
            visible: button.icon.toString() === ""
            anchors.centerIn: parent
            text: button.label
            textFormat: Text.PlainText
            color: Cerdr.theme.text
            font.pixelSize: Cerdr.theme.fontSize
        }
    }

    property var pointed: null  // 鼠标所在的按钮

    Text {
        objectName: "location"
        visible: root.options.location
        anchors { left: parent.left; leftMargin: 12; right: note.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        text: !root.workspace ? ""
              : [root.workspace.label, Cerdr.shortPath(root.workspace.folder), root.workspace.branch].filter(s => s).join("  ·  ")
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    Text {
        id: note
        objectName: "buttonHint"
        anchors { right: row.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
        text: root.pointed ? root.pointed.hint : ""
        textFormat: Text.PlainText
        color: Cerdr.theme.text
        font.pixelSize: Cerdr.theme.smallFontSize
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
                open: !modelData.multiple && root.workspace !== null && root.workspace.openMods.includes(modelData.mod)
                onPressed: Cerdr.toggle(modelData.mod, modelData.function)
            }
        }
        Button {
            objectName: "button-more"
            label: "⋯"
            hint: [qsTr("全部 mod"), Cerdr.shortcuts["mod.menu"]].filter(s => s).join("  ")
            onPressed: Cerdr.call("mod.menu")
        }
    }
}
