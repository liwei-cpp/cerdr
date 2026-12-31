import QtQuick
import Cerdr

// agent 列表中的一项：名字，在等什么、多久了。点击后转到它，✕ 关闭它所在的面板。
// name 是 mod 给它起的部件名；高度由内容决定。列表收起、很窄的时候只有图片或者所在工作区的编号，加上状态的圆点
Part {
    id: root

    property Agent agent: null
    property bool placed: true     // 写明在哪个工作区
    property var pictures: ({})    // 前面的图片，resting、working、blocked 各一组，figureSize 是高度。直接写 mod 的 options
    property bool grouped: false   // 上方的标题已经写明是等你处理、已完成、工作中还是空闲
    property SideNote note: null   // 很窄的时候，在旁边写明是哪一个，也在那里改名
    property real side: look.padding ?? 12
    property real rightSide: look.padding ?? 12
    readonly property real unit: (Cerdr.theme.fontSize + look.larger) / 14  // 行高随字号变化
    readonly property bool waiting: agent.group === "waiting"
    readonly property bool noted: waiting && agent.status.text !== ""  // 写明在等什么
    // 所在的工作区正在显示。工作区已经用别的方式表示时设为 false
    property bool lit: agent.workspace === Cerdr.workspaces.current
    readonly property var moving: (waiting ? pictures.blocked : agent.group === "working" ? pictures.working : null) || []
    readonly property var figures: moving.length > 0 ? moving : pictures.resting || []
    readonly property bool narrow: width > 0 && width < 64
    readonly property int lines: 1 + (placed ? 1 : 0) + (noted ? 1 : 0)
    // 图片高，下面有空的地方时，模型单独写一行
    readonly property bool roomy: placed && about.full !== "" && figure.visible && figure.height + 8 >= heightOf(lines + 1)
    readonly property real textHeight: narrow ? 30 * unit : heightOf(lines + (roomy ? 1 : 0))
    readonly property real textLeft: side + (figure.visible ? figure.width + 8 : 0)
    readonly property real room: width - textLeft - rightSide  // 文字能用的宽度
    readonly property bool bare: narrow || figure.visible && room < 48  // 没有地方写文字
    readonly property var says: ({ title: agent.panel.title, detail: agent.workspace.fullLabel, state: [words.name, words.elapsed].filter(s => s).join(" "),
                                   color: words.color, text: noted ? agent.status.text : "" })
    function heightOf(count) { return (Math.max(26, look.height ?? 30) + 18 * (count - 1)) * unit }
    // 右边的说明能用多宽：先给左边的名字留一些，剩下的太窄时不写。宽度为 0 时 Text 不会截断，要另外隐藏
    function besides(name, wanted) {
        const free = room - 8 - Math.min(name.implicitWidth, 48)
        return wanted <= free ? wanted : free >= 30 ? free : 0
    }
    signal menuRequested(point at, var items)  // 用户点了右键，items 交给 PopupMenu

    function rename() {
        const name = agent.terminal ? agent.terminal.name : ""
        if (narrow && root.note) root.note.rename(root, name, now => root.agent.terminal.rename(now))
        else edit.open(name)
    }
    readonly property bool explained: narrow && mouse.hovered
    onExplainedChanged: root.note?.point(root, explained)

    hovered: mouse.hovered || lit  // 正在使用的更深
    selected: agent.panel.active || (agent.asking !== null && agent.asking.active)
    fill: selected ? Cerdr.theme.selected : hovered ? Cerdr.theme.hover : "transparent"
    height: Math.round(Math.max(textHeight, figure.visible ? figure.height + 8 : 0))

    HoverHandler { id: mouse }
    TapHandler { onTapped: root.agent.select() }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: at => root.menuRequested(at.position, (root.agent.terminal ? [{ text: qsTr("改名"), run: () => root.rename() }] : [])
                                                        .concat([{ text: qsTr("关闭"), run: () => root.agent.panel.close() }]))
    }
    StateWords { id: words; status: root.agent.status }

    AnimatedImage {
        id: figure
        objectName: "agentFigure"
        visible: root.figures.length > 0
        x: root.bare ? Math.round((root.width - width) / 2) : root.side
        anchors.verticalCenter: parent.verticalCenter
        height: Math.min(root.pictures.figureSize ?? 40, implicitWidth > 0 ? (root.width - 8) * implicitHeight / implicitWidth : Infinity)
        width: implicitHeight > 0 ? height * implicitWidth / implicitHeight : 0
        source: visible ? root.agent.panel.pick(root.figures) : ""
        paused: root.moving.length === 0 || !root.visible  // 平时不动，否则窗口要不停地重画
        mipmap: true
    }

    PartText {
        look: root.look
        objectName: "agentNumber"
        visible: root.narrow && !figure.visible
        anchors.centerIn: parent
        text: visible ? Cerdr.workspaces.order.indexOf(root.agent.workspace) + 1 : ""
        ink: title.ink
        font.weight: title.font.weight
    }
    Rectangle {
        objectName: "agentMark"
        visible: root.narrow
        x: figure.visible ? Math.min(parent.width, figure.x + figure.width) - width : Math.round(parent.width / 2) + 8
        y: figure.visible ? figure.y + figure.height - height : Math.round(parent.height / 2 - 9 * root.unit)
        width: 8
        height: 8
        radius: 4
        color: words.color
    }
    PartText {
        id: title
        look: root.look
        objectName: "agentName"
        visible: !edit.visible && !root.bare
        anchors { left: parent.left; leftMargin: root.textLeft; right: state.left; rightMargin: state.width > 0 ? 8 : 0 }
        y: (root.height - root.textHeight) / 2 + (Math.max(26, look.height ?? 30) - 26) * root.unit / 2 + 2 * root.unit
        height: 22 * root.unit
        verticalAlignment: Text.AlignVCenter
        text: root.agent.panel.title
        elide: Text.ElideRight
        ink: root.waiting || root.selected ? Cerdr.theme.textStrong : Cerdr.theme.text
        font.weight: root.waiting ? Font.DemiBold : look.boldness
    }
    NameEdit {
        id: edit
        over: title
        anchors.rightMargin: root.rightSide
        onRenamed: name => root.agent.terminal.rename(name)
    }
    PartText {
        id: state
        look: root.look
        detail: true
        meaning: words.status.urgency > 0 && !mouse.hovered ? words.color : undefined
        objectName: "agentState"
        visible: !edit.visible && !root.bare && width > 0
        width: root.besides(title, implicitWidth)
        elide: Text.ElideRight
        anchors { right: parent.right; rightMargin: root.rightSide; baseline: title.baseline }
        readonly property string short: {
            const s = root.agent.status, said = ["done", "working", "idle"].includes(s.state) || (s.state === "blocked" && !s.kind)
            if (!root.grouped || !said) return words.name
            return s.state === "working" && s.progress >= 0 ? s.progress + "%" : ""
        }
        text: mouse.hovered ? "✕" : [short, words.elapsed].filter(s => s).join(" ")
        // 不能用 TapHandler：在可以滚动的列表里，它的点击会被取消
        MouseArea {
            anchors { fill: parent; margins: -8 }
            onClicked: root.agent.panel.close()
        }
    }
    PartText {
        id: place
        look: root.look
        objectName: "agentPlace"
        detail: true
        visible: root.placed && !root.bare
        anchors { left: title.left; right: root.roomy ? parent.right : about.left; rightMargin: root.roomy ? root.rightSide : about.width > 0 ? 8 : 0; top: title.bottom }
        height: 18 * root.unit
        text: root.agent.workspace.fullLabel
        elide: Text.ElideRight
    }
    // 使用的模型，思考强度，上下文用了多少。与所在的工作区写在同一行，放不下时不写思考强度
    PartText {
        id: about
        look: root.look
        objectName: "agentAbout"
        detail: true
        visible: root.placed && !root.bare && width > 0
        x: root.roomy ? root.textLeft : root.width - root.rightSide - width
        y: root.roomy ? place.y + place.height : place.y
        readonly property bool fits: place.implicitWidth + 8 + measure.advanceWidth <= root.room
        width: root.roomy ? root.room : fits ? implicitWidth : root.besides(place, Math.min(implicitWidth, root.room * 0.6))  // 不认识的模型名字可能很长
        height: 18 * root.unit
        elide: Text.ElideRight
        function join(effort) {
            return [root.agent.model, effort, root.agent.contextUsed < 0 ? "" : Math.round(root.agent.contextUsed / 1000) + "k"].filter(s => s).join(" · ")
        }
        readonly property string full: join(root.agent.effort)
        text: root.roomy || fits ? full : join("")
        TextMetrics { id: measure; font: about.font; text: about.full }
    }
    PartText {
        id: note
        look: root.look
        detail: true
        ink: Cerdr.theme.textNote
        visible: root.noted && !root.bare
        anchors { left: title.left; right: parent.right; rightMargin: root.rightSide; top: root.roomy ? about.bottom : root.placed ? place.bottom : title.bottom }
        height: 18 * root.unit
        text: root.agent.status.text
        elide: Text.ElideRight
    }
}
