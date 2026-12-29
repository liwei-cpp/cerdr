import QtQuick
import Cerdr
import "files.js" as Files

// 按名称打开文件：列出当前项目中的文件，输入名称的一部分，上下键选择，回车打开。
// 也可以输入以 / 或 ~/ 开头的完整路径，用来打开项目以外的文件。由哪个 mod 打开，与在终端里点击这个文件相同。
Panel {
    id: root
    objectName: "fileFinder"

    property string project: ""      // 项目的根目录
    property var files: []
    property bool loading: true
    property string problem: ""
    property string note: ""     // 为什么没有全部列出
    readonly property var wanted: Files.read(field.text)
    readonly property var result: Files.search(files, wanted.words, 100)
    property var near: []        // 写的是完整的路径时，以它开头的文件和目录
    readonly property bool byPath: near.length > 0
    readonly property var found: byPath ? near : result.found
    property int selected: 0

    focusItem: field
    onFoundChanged: {
        selected = 0
        list.positionViewAtBeginning()
    }
    Component.onCompleted: {
        const folder = input.folder || (Cerdr.workspaces.current ? Cerdr.workspaces.current.folder : "~")
        exec(Files.command(folder), r => {
            loading = false
            if (r.error || r.code !== 0 && r.code !== 12 && !r.truncated)
                return problem = r.error || r.err.trim() || qsTr("无法读取 %1").arg(Cerdr.shortPath(folder))
            const list = Files.parse(r.out)
            project = list.root
            files = list.files
            if (r.code === 12 || r.truncated) note = qsTr("，文件太多，没有全部列出")
        })
    }

    readonly property string typed: wanted.path
    onTypedChanged: typed ? look.restart() : near = []
    Timer {
        id: look
        interval: 50
        onTriggered: {
            const path = root.typed
            root.exec(Files.near(path), r => { if (path === root.typed) root.near = r.error ? [] : Files.parseNear(r.out) })
        }
    }

    function move(step) {
        if (found.length === 0) return
        selected = Math.max(0, Math.min(found.length - 1, selected + step))
        list.positionViewAtIndex(selected, ListView.Contain)
    }
    function run(index) {
        const file = found[index]
        if (!file) return
        const line = wanted.line
        if (file.path.endsWith("/")) {  // 目录：补全，接着输入
            field.text = field.text.slice(0, field.text.lastIndexOf("/") + 1) + file.path.slice(file.name)
            return
        }
        const path = byPath ? file.path : (project === "/" ? "" : project) + "/" + file.path
        close()
        Cerdr.trigger("click.path", { path: path, line: line })
    }

    PopupBox {
        anchors.fill: parent
        shade: "transparent"
        boxWidth: Math.min(640, width - 48)
        padding: 8
        onPressedOutside: root.close()

        InputField {
            id: field
            objectName: "fileFilter"
            width: parent.width
            padding: 12
            hint: qsTr("文件名的一部分，或者完整的路径，后面可以写行号，例如 main.cpp:20")
            Keys.onUpPressed: root.move(-1)
            Keys.onDownPressed: root.move(1)
            Keys.onPressed: e => {
                e.accepted = e.key === Qt.Key_PageUp || e.key === Qt.Key_PageDown
                if (e.accepted) root.move((e.key === Qt.Key_PageUp ? -1 : 1) * Math.floor(list.height / list.rowHeight))
            }
            Keys.onEscapePressed: root.close()
            onAccepted: root.run(root.selected)
        }
        Item { width: 1; height: 4 }
        ListView {
            id: list
            objectName: "foundFiles"
            readonly property int rowHeight: 30
            width: parent.width
            // 筛选时高度不变，不会跳动
            height: Math.max(3, Math.min(12, Math.floor((root.height - 120) / rowHeight))) * rowHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.found
            Text {
                visible: root.found.length === 0
                x: 12
                width: parent.width - 24
                topPadding: 8
                wrapMode: Text.Wrap
                text: root.loading ? qsTr("正在读取…") : root.problem || qsTr("没有找到")
                textFormat: Text.PlainText
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.fontSize
            }
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                objectName: "found-" + modelData.path
                width: list.width
                height: list.rowHeight
                radius: 4
                color: root.selected === index ? Cerdr.theme.accentBackground : mouse.containsMouse ? Cerdr.theme.hover : "transparent"
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.run(row.index)
                }
                Text {
                    id: name
                    x: 12
                    width: Math.min(implicitWidth, change.x - x - 8)
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.path.slice(row.modelData.name)
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: Cerdr.theme.textStrong
                    font.pixelSize: Cerdr.theme.fontSize
                }
                Text {
                    anchors { left: name.right; leftMargin: 10; right: change.left; rightMargin: 10; baseline: name.baseline }
                    text: Cerdr.shortPath(row.modelData.path.slice(0, Math.max(0, row.modelData.name - 1)))
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
                Text {
                    id: change
                    x: row.width - width - 12
                    anchors.baseline: name.baseline
                    text: row.modelData.change === "new" ? qsTr("新文件") : row.modelData.change === "changed" ? qsTr("有改动") : ""
                    color: Cerdr.theme.textNote
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
            }
        }
        Text {
            objectName: "findingIn"
            visible: root.project !== "" && !root.byPath
            width: parent.width
            leftPadding: 12
            topPadding: 8
            bottomPadding: 2
            text: Cerdr.shortPath(root.project) + " · " + qsTr("%1 个文件").arg(root.result.count) + root.note
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.smallFontSize
        }
    }
}
