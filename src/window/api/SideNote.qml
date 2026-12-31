import QtQuick
import Cerdr

// 很窄的列表旁边的说明：鼠标所在的一项叫什么、在哪里、什么状态。那一项放不下输入框，因此也在这里改名。
// 写在 mod 的最后，显示在面板外面。每一项有 says：title、detail、state、color（状态的颜色）和 text，都可以没有
Outside {
    id: root

    property Item target: null
    readonly property var says: target?.says ?? ({})
    property rect beside  // target 在窗口中的位置
    property size space   // 窗口有多大
    readonly property bool editing: edit.visible
    property var renamed: null
    property bool below: false  // 在下面，右边对齐，例如横着的一排按钮

    // 鼠标是不是在 item 上
    function point(item, on) {
        if (editing) return
        if (on) put(item)
        else if (target === item) target = null
    }
    // 回车后用新的名字调用 done
    function rename(item, name, done) {
        put(item)
        renamed = done
        edit.open(name)
    }
    function close() {
        edit.visible = false
        target = null
    }
    function put(item) {
        moveOut(true)
        const at = item.mapToItem(parent, 0, 0)
        beside = Qt.rect(at.x, at.y, item.width, item.height)
        space = Qt.size(parent.width, parent.height)
        target = item
    }

    visible: target !== null
    readonly property bool leftward: beside.x + beside.width + 6 + width > space.width - 4  // 右边放不下
    x: below ? Math.max(4, beside.x + beside.width - width) : leftward ? beside.x - 6 - width : beside.x + beside.width + 6
    y: below ? beside.y + beside.height + 4 : Math.max(4, Math.min(space.height - height - 4, Math.round(beside.y + (beside.height - height) / 2)))
    width: box.width
    height: box.height

    Part {
        id: box
        objectName: "sideNote"
        name: "popup"
        width: Math.min(360, Math.max(root.editing ? 220 : 0, title.implicitWidth, detail.implicitWidth, state.implicitWidth) + 24)
        height: lines.height + 16
        corner: 6
        fill: Cerdr.theme.popup
        lineWidth: 1

        component Line: PartText {
            look: box.look
            width: box.width - 24
            visible: text !== ""
            elide: Text.ElideRight
        }
        Column {
            id: lines
            x: 12; y: 8
            spacing: 3
            Item {
                width: title.width
                height: title.height
                Line {
                    id: title
                    objectName: "sideTitle"
                    opacity: root.editing ? 0 : 1
                    text: root.says.title ?? ""
                }
                NameEdit {
                    id: edit
                    over: title
                    onRenamed: name => root.renamed(name)
                    onVisibleChanged: if (!visible) root.target = null
                }
            }
            Line {
                id: detail
                objectName: "sideDetail"
                detail: true
                text: root.says.detail ?? ""
            }
            Line {
                id: state
                objectName: "sideState"
                detail: true
                meaning: root.says.color?.a > 0 ? root.says.color : undefined
                text: [root.says.state, root.says.text].filter(s => s).join("  ·  ")
            }
        }
    }
}
