import QtQuick
import Cerdr

// 全部工作区里的 agent，等待处理的在最上面。排列的次序由 Cerdr.agents 决定
Panel {
    id: root
    background: Cerdr.theme.sidebar

    readonly property bool narrow: width > 0 && width < 64  // 列表收起了
    onNarrowChanged: aside.close()

    readonly property var titles: ({ waiting: qsTr("等你处理"), done: qsTr("已完成"), working: qsTr("工作中"), idle: qsTr("空闲") })

    Flickable {
        id: scroll
        anchors.fill: parent
        contentHeight: list.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: list
            width: root.width
            move: Transition { NumberAnimation { properties: "y"; duration: 120 } }
            Repeater {
                model: Cerdr.agents
                Column {
                    id: entry
                    required property Agent agent
                    required property int index
                    readonly property Agent before: index > 0 ? Cerdr.agents.items[index - 1] ?? null : null
                    width: list.width
                    bottomPadding: row.look.spacing ?? 0
                    Part {
                        id: group
                        name: "group"
                        visible: !root.narrow && (entry.before === null || entry.before.group !== entry.agent.group)
                        width: parent.width
                        height: Math.max(20, look.height ?? 30) * row.unit
                        PartText {
                            objectName: "agentGroup"
                            look: group.look
                            detail: true
                            meaning: entry.agent.group === "waiting" ? Cerdr.theme.waiting : undefined
                            x: group.look.padding ?? 12
                            anchors.bottom: parent.bottom  // 靠近下面的内容
                            width: parent.width - 2 * x
                            height: 20 * row.unit
                            verticalAlignment: Text.AlignVCenter
                            text: root.titles[entry.agent.group]
                            elide: Text.ElideRight
                        }
                    }
                    AgentRow {
                        id: row
                        name: "row"
                        objectName: "agent-" + entry.agent.panel.id
                        width: parent.width
                        agent: entry.agent
                        grouped: true
                        pictures: root.options
                        note: aside
                        side: (look.padding ?? 12) + 8  // 比标题缩进一些
                        onMenuRequested: (at, items) => menu.open(row, at, items)
                    }
                }
            }
        }
    }
    PartText {
        objectName: "noAgents"
        visible: Cerdr.agents.count === 0 && !root.narrow
        detail: true
        anchors { left: parent.left; right: parent.right; margins: 12; top: parent.top }
        wrapMode: Text.Wrap
        text: qsTr("agent 运行以后显示在这里。")
    }
    ScrollMark { area: scroll }
    SideNote { id: aside }
    PopupMenu {
        id: menu
        objectName: "agentMenu"
        anchors.fill: parent
        onVisibleChanged: if (visible) aside.close()
    }
}
