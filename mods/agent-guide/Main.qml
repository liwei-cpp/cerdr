import QtQuick
import Cerdr

// 询问用户是否让 Claude Code 与 cerdr 配合：使用 cerdr 的功能，或者写入文件之前先请用户确认。每次询问一件。
// 它会自己出现，这时用户可能正在打字，因此没有默认的按钮，要点击或者用 Tab 选择后按回车。
Panel {
    id: root
    objectName: "agentGuide"

    readonly property bool confirm: input.about === "confirm"
    readonly property var guide: Cerdr.guide
    readonly property var choices: confirm ? [
        { choice: "on", title: qsTr("开启") },
        { choice: "off", title: qsTr("不开启") }
    ] : [
        { choice: "install", title: guide.installed ? qsTr("更新") : qsTr("安装") },
        { choice: "later", title: qsTr("暂不") },
        { choice: "never", title: qsTr("不再询问") }
    ]
    property int selected: -1
    property bool busy: false
    property string problem: ""

    focusItem: keys

    function answer(choice) {
        if (busy) return
        busy = true
        const done = error => {
            busy = false
            problem = error
            if (error) return
            if (choice === "never") Cerdr.notify(qsTr("以后可以运行 cerdr skill install 安装"))
            if (choice === "off") Cerdr.notify(qsTr("以后可以运行 cerdr confirm on 开启"))
            close()
        }
        if (confirm) Cerdr.confirm.set(choice === "on", done)
        else guide.answer(choice, done)
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Cerdr.theme.background, 0.6)
    }
    MouseArea { anchors.fill: parent; onWheel: {} }  // 不让点击落到后面的界面上
    Item {
        id: keys
        Keys.onPressed: e => {
            e.accepted = !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            const n = root.choices.length
            if (e.key === Qt.Key_Tab || e.key === Qt.Key_Right) root.selected = (root.selected + 1) % n
            else if (e.key === Qt.Key_Backtab || e.key === Qt.Key_Left) root.selected = (Math.max(0, root.selected) + n - 1) % n
            else if (e.key === Qt.Key_Escape) root.close()  // 没有回答，下次打开窗口时再问
            else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && root.selected >= 0)
                root.answer(root.choices[root.selected].choice)
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 48)
        height: content.height + 40
        radius: 8
        color: Cerdr.theme.sidebar
        border { color: Cerdr.theme.border; width: 1 }

        Column {
            id: content
            x: 24; y: 20
            width: parent.width - 48
            spacing: 14

            Text {
                width: parent.width
                text: root.confirm ? qsTr("%1 写入文件之前，先显示对比？").arg(Cerdr.confirm.agent)
                                   : qsTr("让 %1 使用 cerdr 的功能？").arg(root.guide.agent)
                wrapMode: Text.Wrap
                color: Cerdr.theme.textStrong
                font.pixelSize: Cerdr.theme.fontSize + 3
            }
            Text {
                width: parent.width
                text: root.confirm
                      ? qsTr("它在终端里询问“是否允许修改”时，旁边会显示修改前后的对比。你可以同意，也可以在某一行写下意见，让它改好再来。直接在终端里回答也一样有效。\n\n只在 cerdr 的终端里起作用，在其它地方使用 %1 时与原来完全一样。它不询问的时候（例如自动模式）不会显示。").arg(Cerdr.confirm.agent)
                      : qsTr("安装一份说明后，它就知道可以使用下面的功能。例如你说“改完让我看一下”，它会打开相应的面板，等你处理完再继续。")
                wrapMode: Text.Wrap
                color: Cerdr.theme.text
                font.pixelSize: Cerdr.theme.fontSize
            }
            ListView {
                id: list
                visible: !root.confirm
                width: parent.width
                height: Math.min(contentHeight, Math.max(90, root.height - 360))
                clip: true
                spacing: 6
                boundsBehavior: Flickable.StopAtBounds
                model: root.confirm ? [] : root.guide.functions
                delegate: Rectangle {
                    id: entry
                    required property var modelData
                    objectName: "guideFunction"
                    width: list.width
                    height: lines.height + 16
                    radius: 4
                    color: Cerdr.theme.input
                    Column {
                        id: lines
                        x: 12; y: 8
                        width: parent.width - 24
                        spacing: 4
                        Item {
                            width: parent.width
                            height: name.height
                            Text {
                                id: name
                                width: Math.min(implicitWidth, parent.width - from.width - 12)
                                text: entry.modelData.title
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: Cerdr.theme.textStrong
                                font.pixelSize: Cerdr.theme.fontSize
                            }
                            Text {
                                id: from
                                anchors { right: parent.right; verticalCenter: name.verticalCenter }
                                text: (entry.modelData.approved || !root.guide.installed ? "" : qsTr("新增 · "))
                                      + qsTr("由“%1”提供").arg(entry.modelData.mod)
                                textFormat: Text.PlainText
                                color: Cerdr.theme.textDim
                                font.pixelSize: Cerdr.theme.smallFontSize
                            }
                        }
                        Text {  // 原样显示：这段文字会成为给 agent 的说明
                            width: parent.width
                            text: entry.modelData.description
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: Cerdr.theme.text
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                    }
                }
            }
            Text {
                width: parent.width
                text: root.confirm
                      ? qsTr("会在 %1 中增加一条 hook，不改动其它设置。随时可以运行 cerdr confirm off 去掉。").arg(Cerdr.shortPath(Cerdr.confirm.file))
                      : qsTr("只写入 %1，不改动 %2 的其它设置。已经在运行的 %2 要重新打开才会生效。")
                        .arg(Cerdr.shortPath(root.guide.file)).arg(root.guide.agent)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            Text {
                objectName: "guideNote"
                visible: text !== ""
                width: parent.width
                text: root.problem || (!root.confirm && root.guide.edited ? qsTr("这个文件已经存在，并且不是 cerdr 写入的内容，安装会覆盖它。") : "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: root.problem ? Cerdr.theme.error : Cerdr.theme.waiting
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            Row {
                spacing: 10
                Repeater {
                    model: root.choices
                    Rectangle {
                        id: button
                        required property var modelData
                        required property int index
                        readonly property bool primary: index === 0
                        objectName: "guide-" + modelData.choice
                        width: label.implicitWidth + 32
                        height: 32
                        radius: 4
                        opacity: root.busy ? 0.5 : 1
                        color: primary ? (mouse.hovered ? Cerdr.theme.accent : Cerdr.theme.accentBackground)
                                       : mouse.hovered ? Cerdr.theme.selected : Cerdr.theme.raised
                        border { width: root.selected === index ? 2 : 0; color: Cerdr.theme.textStrong }
                        HoverHandler { id: mouse }
                        TapHandler { onTapped: root.answer(button.modelData.choice) }
                        Text {
                            id: label
                            anchors.centerIn: parent
                            text: button.modelData.title
                            color: Cerdr.theme.textStrong
                            font.pixelSize: Cerdr.theme.fontSize
                        }
                    }
                }
            }
        }
    }
}
