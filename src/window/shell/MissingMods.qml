import QtQuick
import Cerdr
import Cerdr.Shell

// layout 用到的 mod 没有安装时，请用户决定安装哪几个。mod 是能运行的程序，因此写明从哪里取得，
// 默认选中“先不安装”；由窗口自己显示，mod 不能代替用户同意。
Item {
    id: root

    property string name: ""        // 正在说明的 layout，为空时不显示
    property bool agreeing: false   // 选中的是安装
    property int current: -1        // 用键盘选到的一项
    property var refused: []        // 去掉了勾的 mod
    property var installing: []     // 正在安装的 mod
    property bool settled: false    // 已经装好，等后台发现它们
    property var failed: ({})       // mod → 没有装上的原因
    readonly property bool shown: name !== ""
    readonly property bool busy: installing.length > 0
    readonly property var layout: Cerdr.layouts.find(l => l.id === name) || null
    readonly property var missing: layout ? layout.missing : []
    readonly property bool possible: missing.some(m => m.from)  // 有能直接安装的
    readonly property var wanted: missing.filter(m => m.from && !refused.includes(m.mod)).map(m => m.mod)
    signal finished(string message)  // 对话框关上以后才装好，或者没有装上

    function open(layout) {
        if (busy) return
        agreeing = settled = false
        current = -1
        refused = []
        failed = {}
        name = layout
    }
    function close() {
        name = ""
        installing = []
        if (Shell.asks) Shell.markAsked()  // 以后不再询问，在 layout 列表中仍然能安装
    }
    function toggle(index) {
        const m = missing[index]
        if (!m || !m.from || busy) return
        refused = refused.includes(m.mod) ? refused.filter(r => r !== m.mod) : refused.concat([m.mod])
    }
    function move(step) {
        if (missing.length === 0) return
        current = current < 0 ? (step > 0 ? 0 : missing.length - 1) : (current + step + missing.length) % missing.length
        list.positionViewAtIndex(current, ListView.Contain)
    }
    function install() {
        const about = name, mods = wanted
        if (busy || mods.length === 0) return
        installing = mods
        settled = false
        failed = {}
        Shell.installMods(about, mods, (installed, problems, error) => {
            const wrong = {}
            for (const p of error ? mods.map(m => ({ mod: m })) : problems) wrong[p.mod] = error || p.message
            const all = Object.values(wrong)
            if (name !== about) return finished(all[0] || qsTr("已经安装 %1").arg(installed.join("、")))
            failed = wrong
            if (all.length > 0) return installing = []
            settled = true
            waiting.restart()
            look()
        })
    }
    Timer {  // 装上了，但是一直没有变化
        id: waiting
        interval: 5000
        onTriggered: root.installing = []
    }
    // 装好以后，后台发现新的 mod 时 missing 随之变化
    onMissingChanged: Qt.callLater(look)
    function look() {
        if (!shown || (busy && !settled)) return
        if (missing.length === 0 || (busy && !missing.some(m => installing.includes(m.mod)))) close()
    }

    Keys.onPressed: e => {
        e.accepted = true
        if (e.key === Qt.Key_Escape) close()
        else if (e.key === Qt.Key_Up) move(-1)
        else if (e.key === Qt.Key_Down) move(1)
        else if (e.isAutoRepeat) return
        else if ([Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Left, Qt.Key_Right].includes(e.key)) agreeing = !agreeing
        else if (e.key === Qt.Key_Space) toggle(current)
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) box.pressed(box.chosen)
    }

    // 没有它会怎样。由谁代替是后台决定的
    function without(m) {
        const says = m.places.map(p =>
            p.part === "window" ? (p.instead ? qsTr("它的位置由“%1”代替").arg(p.instead) : qsTr("它在窗口上的位置空着"))
            : p.part === "toolbar" ? (p.instead ? qsTr("工具栏上的按钮换成“%1”").arg(p.instead) : qsTr("工具栏上少一个按钮"))
            : p.part === "panel" ? qsTr("标题栏换成“%1”").arg(p.instead)
            : qsTr("工作区里没有它，位置让给别的面板"))
        return says.length > 0 ? qsTr("不装时：%1").arg(says.join(qsTr("，"))) : qsTr("不装也不影响摆放")
    }

    DialogBox {
        id: box
        anchors.fill: parent
        boxWidth: Math.min(500, width - 16)
        visible: root.shown
        name: "missing"
        title: root.layout ? qsTr("“%1”用到的 mod 没有安装").arg(root.layout.title) : ""
        note: root.possible ? qsTr("mod 是在 cerdr 里运行的程序，请只安装你信任的。不安装也能使用这个 layout，以后可以在 layout 列表中安装。")
                            : qsTr("没有安装也能使用这个 layout，装好以后自动生效。")
        buttons: root.busy ? [{ name: "later", text: qsTr("正在安装，在后台继续") }]
               : root.possible ? [{ name: "later", text: qsTr("先不安装") },
                                  { name: "install", disabled: root.wanted.length === 0,
                                    text: root.missing.length > 1 ? qsTr("安装选中的 %1 个").arg(root.wanted.length) : qsTr("安装") }]
                               : [{ name: "later", text: qsTr("知道了") }]
        chosen: root.agreeing && !root.busy && root.wanted.length > 0 ? 1 : 0
        onPressed: index => index === 1 ? root.install() : root.close()

        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, Math.max(80, root.height - 260))
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.missing
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property string problem: root.failed[modelData.mod] || ""
                objectName: "missingRow-" + modelData.mod
                width: list.width
                height: texts.height + 14
                radius: 4
                color: root.current === index ? Cerdr.theme.selected : mouse.containsMouse && modelData.from ? Cerdr.theme.hover : "transparent"

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.toggle(row.index)
                }
                CheckMark {
                    id: check
                    objectName: "missingCheck"
                    visible: root.possible
                    x: 8
                    y: texts.y + (label.height - height) / 2
                    enabled: !!row.modelData.from && !root.busy
                    checked: root.wanted.includes(row.modelData.mod)
                }
                Column {
                    id: texts
                    objectName: "missingAbout"
                    x: check.visible ? 34 : 8
                    y: 7
                    width: parent.width - x - 8
                    spacing: 2
                    Text {
                        id: label
                        width: parent.width
                        text: row.modelData.mod
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Cerdr.theme.textStrong
                        font.pixelSize: Cerdr.theme.fontSize
                    }
                    Text {
                        width: parent.width
                        text: root.without(row.modelData)
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Cerdr.theme.text
                        font.pixelSize: Cerdr.theme.smallFontSize
                    }
                    Text {
                        width: parent.width
                        text: row.problem || row.modelData.from || qsTr("layout 没有写从哪里取得，请自己安装")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: row.problem ? Cerdr.theme.error : Cerdr.theme.textDim
                        font.pixelSize: Cerdr.theme.smallFontSize
                    }
                }
            }
        }
    }
}
