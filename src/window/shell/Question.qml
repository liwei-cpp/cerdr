import QtQuick
import Cerdr

// 关闭或换掉有内容会丢失的面板之前，请用户确认。显示在这个面板的中间；没有在问的时候什么也不显示。
// 默认选中“取消”，随手按下的回车不会丢失内容。
Item {
    id: root

    property QtObject about: null  // 有关的工作区或面板，它自行结束时自动变为空，不再询问
    property bool closing: false   // 是否在问关闭，这时再按一次关闭的快捷键就是同意
    property Item over: null       // 显示在它的中间
    property string title: ""
    property var reasons: []       // 会丢失什么
    property string note: ""
    property string agreeText: ""
    property var action: null      // 用户同意后执行
    property bool agreeing: false  // 选中的是同意

    readonly property rect area: about && over ? over.mapToItem(root, Qt.rect(0, 0, over.width, over.height))
                                               : Qt.rect(0, 0, width, height)

    // what 中是以上各项
    function ask(what) {
        agreeing = false
        closing = !!what.closing
        over = what.over
        title = what.title
        reasons = what.reasons
        note = what.note || ""
        agreeText = what.agree
        action = what.action
        about = what.about
    }
    function agree() {
        about = null
        action()
    }

    Keys.onPressed: e => {
        e.accepted = true
        if ([Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Left, Qt.Key_Right].includes(e.key)) agreeing = !agreeing
        else if (e.key === Qt.Key_Escape) about = null
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            if (agreeing) agree()
            else about = null
        }
    }

    DialogBox {
        anchors.fill: parent
        visible: root.about !== null
        name: "question"
        area: root.area
        title: root.title
        reasons: root.reasons
        note: root.note
        buttons: [{ name: "cancel", text: qsTr("取消") }, { name: "agree", text: root.agreeText }]
        chosen: root.agreeing ? 1 : 0
        onPressed: index => index === 1 ? root.agree() : root.about = null
        onPressedOutside: root.about = null  // 点击别处就是取消
    }
}
