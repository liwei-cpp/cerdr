import QtQuick
import Cerdr
import "diff.js" as Diff

// 把 git 仓库中的改动左右对照显示，左边是改动前。只能填写总体意见，用来示范：
// 同一个功能（diff.view）可以由几个 mod 提供，用户在标题栏上切换；一个 mod 也可以提供几个功能，
// 这里还有 edit.confirm：agent 准备写入一个文件时，请用户决定。
Panel {
    id: root
    objectName: "sideBySide"

    property var rows: []
    property string problem: ""
    property bool loading: false
    property int loads: 0  // 只使用最后一次读取的结果

    // 确认写入。用户决定以后面板还会留着，等待下一处修改
    readonly property bool confirming: input.after !== undefined
    readonly property bool idle: confirming && call === ""

    title: qsTr("左右对照")
    focusItem: opinion
    dirty: opinion.text.trim() !== "" && !idle
    dirtyReason: qsTr("意见还没有提交")

    Component.onCompleted: {
        if (savedState) opinion.text = savedState.opinion
        load()
    }
    onInputChanged: Qt.callLater(load)
    onCallChanged: {
        if (confirming) opinion.text = ""  // 意见只针对一次修改
        if (call !== "") Qt.callLater(load)
    }

    function load() {
        if (confirming) {
            problem = ""
            const folder = (input.folder || workspace.folder) + "/"
            const name = input.file.startsWith(folder) ? input.file.slice(folder.length) : input.file
            rows = Diff.parse("diff --git a b/" + name + "\n" + Cerdr.compare(input.before, input.after))
            return
        }
        const mine = ++loads
        loading = true
        exec({ argv: ["sh", "-c", Diff.script, "sh", input.base || "HEAD"], cwd: input.repo || workspace.folder }, r => {
            if (mine !== loads) return
            loading = false
            problem = r.error || (r.code === 0 ? "" : r.err.trim() || qsTr("无法读取改动"))
            rows = problem ? [] : Diff.parse(r.out)
            // agent 在等结果时，没有可以看的就立即告诉它
            if (call !== "" && (problem || rows.length === 0)) fail(problem || qsTr("没有改动"))
        })
    }
    onAgreed: if (opinion.text.trim() === "") submit()
    function submit() {
        const text = opinion.text.trim()
        if (idle) return
        if (confirming) return complete(text ? { accept: false, summary: text } : { accept: true })
        if (call !== "" || !text) return complete(text ? { summary: text } : {})
        // 用户自己打开的，把意见填入这个工作区里 agent 的终端
        const agent = workspace.terminals.find(t => t.state !== "")
        if (!agent) return Cerdr.notify(qsTr("这个工作区里没有 agent"))
        Cerdr.terminals.paste(agent, text)
        complete()
    }

    component Side: Rectangle {
        property var line: null    // 这一边的内容，没有时为空
        property bool changed: false
        property color tint
        width: view.width / 2
        height: parent.height
        implicitHeight: content.lineCount > 1 ? content.contentHeight + 2 : 20  // 太长的行自动换行
        color: !line ? Cerdr.theme.sidebar : changed ? tint : Cerdr.theme.background
        clip: true
        Text {
            id: number
            width: 40
            horizontalAlignment: Text.AlignRight
            text: parent.line ? parent.line.line : ""
            color: Cerdr.theme.textDim
            font { family: Cerdr.theme.terminalFont; pixelSize: Cerdr.theme.fontSize - 1 }
        }
        Text {
            id: content
            anchors { left: number.right; leftMargin: 10; right: parent.right; rightMargin: 6 }
            text: parent.line ? parent.line.text : ""
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Cerdr.theme.text
            font: number.font
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Cerdr.theme.background
    }
    ListView {
        id: view
        objectName: "columns"
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: foot.top }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.rows
        delegate: Item {
            id: row
            required property var modelData
            readonly property bool heading: modelData.title !== undefined
            width: view.width
            // 两边一样高，左右才能对齐
            height: !heading ? Math.max(left.implicitHeight, right.implicitHeight) : modelData.file ? 30 : 20
            Rectangle {
                visible: row.heading
                anchors.fill: parent
                color: Cerdr.theme.sidebar
                Text {
                    anchors { left: parent.left; leftMargin: 12; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: row.modelData.title || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.modelData.file ? Cerdr.theme.textStrong : Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                    font.weight: row.modelData.file ? Font.DemiBold : Font.Normal
                }
            }
            Row {
                visible: !row.heading
                height: parent.height
                Side {
                    id: left
                    line: row.modelData.before || null
                    changed: row.modelData.changed === true
                    tint: Cerdr.theme.removedBackground
                }
                Side {
                    id: right
                    line: row.modelData.after || null
                    changed: row.modelData.changed === true
                    tint: Cerdr.theme.addedBackground
                }
            }
        }
    }
    Rectangle {
        x: view.width / 2
        height: view.height
        width: 1
        color: Cerdr.theme.border
    }
    Text {
        visible: root.rows.length === 0
        anchors.centerIn: view
        width: Math.min(implicitWidth, view.width - 24)
        wrapMode: Text.Wrap
        text: root.problem || (root.loading ? qsTr("正在读取…") : qsTr("没有改动"))
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }

    Rectangle {
        id: foot
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 44
        color: Cerdr.theme.sidebar
        Rectangle {
            anchors { left: parent.left; leftMargin: 12; right: done.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            height: 28
            radius: 4
            color: Cerdr.theme.input
            TextInput {
                id: opinion
                objectName: "opinion"
                anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                color: Cerdr.theme.text
                font.pixelSize: Cerdr.theme.fontSize
                onTextEdited: root.savedState = { opinion: text }
                onAccepted: if (!root.confirming || text.trim() !== "") root.submit()  // 同意写入要点击按钮
                Text {
                    visible: opinion.text === "" && opinion.preeditText === ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("总体意见")
                    color: Cerdr.theme.textDim
                    font: opinion.font
                }
            }
        }
        Rectangle {
            id: done
            objectName: "done"
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            width: label.implicitWidth + 24
            height: 28
            radius: 4
            color: Cerdr.theme.accentBackground
            visible: !root.idle
            TapHandler { onTapped: root.submit() }
            Text {
                id: label
                anchors.centerIn: parent
                text: root.confirming ? (opinion.text.trim() !== "" ? qsTr("不写入，提交意见") : qsTr("同意，写入"))
                      : opinion.text.trim() !== "" ? qsTr("提交意见") : root.call !== "" ? qsTr("没有意见") : qsTr("关闭")
                color: Cerdr.theme.textStrong
                font.pixelSize: Cerdr.theme.fontSize
            }
        }
    }
}
