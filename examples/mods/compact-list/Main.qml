import QtQuick
import Cerdr

// 示例：代替自带的工作区列表，每个工作区只占一行。
// 安装：mkdir -p ~/.config/cerdr/mods && cp -r examples/mods/compact-list ~/.config/cerdr/mods/
// 修改并保存后立即生效，删除目录即恢复自带的列表。
Panel {
    id: root

    function colorOf(terminal) {
        const theme = Cerdr.theme
        if (!terminal) return theme.border
        return { blocked: theme.waiting, error: theme.error, done: theme.done, working: theme.working }[terminal.state]
               || theme.textDim
    }

    Rectangle {
        anchors.fill: parent
        color: Cerdr.theme.sidebar
    }
    ListView {
        id: list
        anchors { fill: parent; topMargin: 6; bottomMargin: 40 }
        model: Cerdr.workspaces.order  // 需要处理的排在前面
        delegate: Rectangle {
            id: row
            required property Workspace modelData
            objectName: "compact-" + modelData.id
            width: list.width
            height: 28
            color: Cerdr.workspaces.current === modelData ? Cerdr.theme.selected : "transparent"
            Rectangle {
                width: 4
                height: parent.height
                color: root.colorOf(row.modelData.terminal)
            }
            Text {
                anchors { fill: parent; leftMargin: 14; rightMargin: 8 }
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.modelData.label
                color: Cerdr.theme.text
                font { pixelSize: Cerdr.theme.fontSize; weight: row.modelData.urgency > 0 ? Font.DemiBold : Font.Normal }
            }
            TapHandler { onTapped: Cerdr.workspaces.select(row.modelData) }
        }
    }
    Text {
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 12 }
        text: qsTr("＋ 新建")
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
        TapHandler {
            margin: 8
            onTapped: Cerdr.call("workspace.new")
        }
    }
}
