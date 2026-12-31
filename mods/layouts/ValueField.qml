import QtQuick
import Cerdr

// 修改一个值的输入框。回车或者点到别处时生效，按 Esc 或者写得不对时恢复成现在的
InputField {
    id: root
    property string now  // 现在的值
    property var read: text => text  // 把输入的内容变成值，不能用时返回空
    signal chosen(string value)
    signal done()

    function finish() {
        const value = read(text)
        if (value !== "" && value !== now) chosen(value)
        text = now
    }

    padding: 8
    onNowChanged: if (!activeFocus) text = now
    Component.onCompleted: text = now
    onActiveFocusChanged: if (!activeFocus) finish()
    onAccepted: done()  // 键盘离开时生效
    Keys.onEscapePressed: {
        text = now
        done()
    }
}
