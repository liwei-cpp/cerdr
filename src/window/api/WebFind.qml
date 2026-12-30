import QtQuick
import Cerdr

// 在 WebPage 的网页中查找文字，盖在它的右上角，由 WebPage 打开和关闭
Part {
    id: root
    property Item view: null   // 其中的 WebEngineView
    property int found: 0      // 共有几处
    property int now: 0        // 现在是第几处
    signal closed()

    function open() {
        visible = true
        words.forceActiveFocus()
        words.selectAll()
        start()
    }
    function close() {
        if (!visible) return
        visible = false
        if (view) view.findText("")
        closed()
    }
    // 文字变了：重新开始。浏览器从选中的地方往后找，而找到的就是选中的，因此先取消，否则每输入一个字就跳到下一处
    function start() {
        const text = words.text
        if (text === "") found = now = 0
        view.runJavaScript("getSelection().removeAllRanges()", () => { if (visible && text === words.text) view.findText(text) })
    }
    // 下一处或者上一处
    function step(back) {
        if (words.text !== "") view.findText(words.text, back ? 1 : 0)  // 1 是 WebEngineView.FindBackward
    }
    Connections {
        target: root.view
        function onFindTextFinished(result) {
            root.found = result.numberOfMatches
            root.now = result.activeMatch
        }
    }

    name: "popup"
    visible: false
    width: Math.min(320, parent.width - 24)
    height: 40
    corner: 6
    fill: Cerdr.theme.popup
    lineWidth: 1

    MouseArea {  // 点击和滚动不能落到下面的网页上
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: {}
    }
    InputField {
        id: words
        objectName: "webFind"
        anchors { left: parent.left; right: count.left; margins: 5; verticalCenter: parent.verticalCenter }
        height: 30
        hint: qsTr("查找")
        onTextChanged: if (root.visible) root.start()
        Keys.onPressed: e => {
            const enter = e.key === Qt.Key_Return || e.key === Qt.Key_Enter
            if (enter) root.step(e.modifiers & Qt.ShiftModifier)
            else if (e.key === Qt.Key_Escape) root.close()
            e.accepted = enter || e.key === Qt.Key_Escape
        }
    }
    PartText {
        id: count
        objectName: "webFindCount"
        look: root.look
        detail: true
        anchors { right: buttons.left; rightMargin: 4; verticalCenter: parent.verticalCenter }
        width: Math.max(44, implicitWidth)
        horizontalAlignment: Text.AlignHCenter
        text: words.text === "" ? "" : root.found ? root.now + " / " + root.found : qsTr("没有")
    }
    Row {
        id: buttons
        anchors { right: parent.right; rightMargin: 5; verticalCenter: parent.verticalCenter }
        IconButton { objectName: "webFindBack"; label: "↑"; width: 24; onClicked: root.step(true) }
        IconButton { objectName: "webFindNext"; label: "↓"; width: 24; onClicked: root.step(false) }
        IconButton { objectName: "webFindClose"; label: "✕"; width: 24; onClicked: root.close() }
    }
}
