import QtQuick
import Cerdr

// 一个项目的全部 worktree：可以打开，或者选择一些删除。默认选中没有用处、删除后不会丢失内容的。
Panel {
    id: root
    objectName: "worktrees"

    property var found: null     // 还没有得到时为空
    property string project: ""
    property string note: ""     // 上一次操作的结果，或者错误
    property bool busy: false

    readonly property var used: list.items.filter(t => t.users.length > 0)

    focusItem: keys
    Component.onCompleted: look()

    function look() {
        Cerdr.worktrees.list(input.folder, (result, error) => {
            busy = false
            if (error) note = error
            project = result ? result.project : project
            found = result ? result.worktrees : []
        })
    }
    function remove() {
        if (busy || list.chosen.length === 0) return
        busy = true
        note = ""
        Cerdr.worktrees.remove(list.chosen, problem => {
            note = problem
            look()
        })
    }
    // 已经有工作区在其中时转到它
    function open(worktree) {
        const there = Cerdr.workspaces.order.find(w => w.terminals.some(t => t.repo === worktree.path))
        close()
        if (there) Cerdr.workspaces.select(there)
        else Cerdr.workspaces.create({ folder: worktree.path })
    }

    Item {
        id: keys
        Keys.onUpPressed: list.move(-1)
        Keys.onDownPressed: list.move(1)
        Keys.onSpacePressed: list.toggle(list.current)
        Keys.onReturnPressed: if (list.items[list.current]) root.open(list.items[list.current])
        Keys.onEnterPressed: if (list.items[list.current]) root.open(list.items[list.current])
        Keys.onEscapePressed: root.close()
    }

    PopupBox {
        anchors.fill: parent
        boxWidth: Math.min(620, width - 48)
        spacing: 12
        onPressedOutside: root.close()

        Text {
            width: parent.width
            text: root.project ? qsTr("%1 的 worktree").arg(root.project.split("/").pop()) : qsTr("worktree")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Cerdr.theme.textStrong
            font.pixelSize: Cerdr.theme.fontSize + 2
        }
        WorktreeList {
            id: list
            width: parent.width
            visible: items.length > 0
            maximumHeight: Math.max(96, root.height - 290)
            items: root.found || []
            detailed: true
            enabled: !root.busy
            onOpened: worktree => root.open(worktree)
        }
        Text {
            visible: list.items.length === 0
            width: parent.width
            text: root.found ? qsTr("除了主目录，没有别的 worktree。") : qsTr("正在查看…")
            color: Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.fontSize
        }
        Text {
            objectName: "worktreesUsed"
            visible: root.used.length > 0
            width: parent.width
            // 关闭工作区时，只有用户自己建的就不询问
            text: root.used.some(t => t.by && t.users.some(u => list.workspaceOf(u)))
                  ? qsTr("正在使用的不能删除，关闭使用它的工作区时可以一起删除。") : qsTr("正在使用的不能删除。")
            wrapMode: Text.Wrap
            color: Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.smallFontSize
        }
        Text {
            objectName: "worktreesNote"
            visible: text !== ""
            width: parent.width
            text: root.busy ? qsTr("正在删除…") : root.note
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: root.busy ? Cerdr.theme.textDim : Cerdr.theme.waiting
            font.pixelSize: Cerdr.theme.fontSize
        }
        Item {
            width: parent.width
            height: 32
            Text {
                visible: list.items.length > 0
                anchors { left: parent.left; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                text: qsTr("空格 选择   回车 打开")
                elide: Text.ElideRight
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: 10
                TextButton {
                    objectName: "removeWorktrees"
                    height: 32
                    padding: 16
                    visible: list.items.length > 0
                    enabled: list.chosen.length > 0 && !root.busy
                    text: list.chosen.length > 0 ? qsTr("删除选中的 %1 个").arg(list.chosen.length) : qsTr("删除选中的")
                    onClicked: root.remove()
                }
                TextButton {
                    height: 32
                    padding: 16
                    text: qsTr("关闭")
                    onClicked: root.close()
                }
            }
        }
    }
}
