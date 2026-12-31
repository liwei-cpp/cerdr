import QtQuick
import Cerdr

// 上半部分是当前面板的 mod：名称、说明和它自己列出的快捷键（Panel.shortcuts）。下半部分是 cerdr 的，来自触发规则，
// 因此用户改过的也是对的。只用来查看。
Panel {
    id: root
    objectName: "help"

    readonly property Workspace workspace: Cerdr.workspaces.current
    readonly property PanelInfo target: workspace ? workspace.panels.items.find(p => p.active) || null : null
    readonly property var mod: target ? Cerdr.mods.find(m => m.id === target.mod) || null : null
    readonly property var own: target ? target.shortcuts.filter(s => s && s.keys) : []
    // 同一类的放在一起，常用的在前。其余的在最后
    readonly property var kinds: ["workspace.new", "workspace", "panel", "mod", "layout", ""]
    readonly property var common: Object.keys(Cerdr.shortcuts).filter(f => Cerdr.functions[f]).map(f => ({
        id: f, keys: Cerdr.shortcuts[f], text: Cerdr.functions[f].title,
        place: kinds.findIndex(k => f.startsWith(k)) }))
        .sort((a, b) => a.place - b.place || (a.id < b.id ? -1 : 1))

    focusItem: keys

    // 按键的写法 → 显示的样子
    readonly property var names: ({ Left: "←", Right: "→", Up: "↑", Down: "↓", Click: qsTr("点击") })
    function shown(keys) {
        return [].concat(keys).map(k => k.replace(/[A-Za-z]+$/, name => names[name] || name)).join("   ")
    }
    function scroll(by) {
        list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY + by))
    }

    Item {
        id: keys
        Keys.onEscapePressed: root.close()
        Keys.onUpPressed: root.scroll(-28)
        Keys.onDownPressed: root.scroll(28)
        Keys.onPressed: e => {
            e.accepted = e.key === Qt.Key_PageUp || e.key === Qt.Key_PageDown
            if (e.accepted) root.scroll((e.key === Qt.Key_PageUp ? -1 : 1) * list.height)
        }
    }

    component Entry: Item {
        required property var modelData
        width: parent.width
        height: 28 + what.height - what.height / what.lineCount
        PartText {
            id: what
            look: popup.box.look
            anchors { left: parent.left; right: key.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
            text: parent.modelData.text || ""
            wrapMode: Text.Wrap
        }
        PartText {
            id: key
            objectName: "key-" + (parent.modelData.id || parent.modelData.text)
            look: popup.box.look
            detail: true
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: root.shown(parent.modelData.keys)
        }
    }
    component Heading: PartText {
        look: popup.box.look
        width: parent.width
        bottomPadding: 4
        elide: Text.ElideRight
        font.weight: Font.DemiBold
    }

    PopupBox {
        id: popup
        anchors.fill: parent
        boxWidth: Math.min(480, width - 48)
        onPressedOutside: root.close()

        Item {
            width: parent.width
            height: Math.min(all.height, root.height - 48 - 2 * popup.verticalPadding)  // 放不下时可以滚动

            Flickable {
                id: list
                objectName: "helpList"
                anchors.fill: parent
                contentHeight: all.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Column {
                    id: all
                    width: parent.width - (list.contentHeight > list.height ? 14 : 0)  // 给滚动条让出位置

                    Column {
                        objectName: "helpMod"
                        visible: root.target !== null
                        width: parent.width
                        Heading {
                            objectName: "helpTitle"
                            text: root.mod ? root.mod.title : root.target ? root.target.title : ""
                        }
                        PartText {
                            objectName: "helpAbout"
                            look: popup.box.look
                            ink: Cerdr.theme.text
                            visible: text !== ""
                            width: parent.width
                            bottomPadding: 6
                            text: root.mod ? root.mod.description : ""
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: root.own
                            Entry {}
                        }
                        Item { width: 1; height: 10 }
                        Rectangle { width: parent.width; height: 1; color: Cerdr.theme.border }
                        Item { width: 1; height: 12 }
                    }
                    Heading { text: qsTr("cerdr 的快捷键") }
                    Repeater {
                        model: root.common
                        Entry {}
                    }
                }
            }
            Rectangle {  // 现在在哪一部分
                visible: list.contentHeight > list.height
                x: list.width - width
                y: list.visibleArea.yPosition * list.height
                width: 6
                height: Math.max(24, list.visibleArea.heightRatio * list.height)
                radius: 3
                color: Cerdr.theme.scrollbar
            }
        }
    }
}
