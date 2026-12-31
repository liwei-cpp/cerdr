import QtQuick

// 现在能用的快捷键，按 Ctrl+F1 时列出，用不了的不列。按键在网页中处理，见 page.js 和 jump.js，
// 其余的是 Monaco 自己的；全部的可以从它的 F1 里找到。
QtObject {
    property var file: null      // 正在看的，没有时为空
    property int count: 0        // 打开了几个文件
    property bool comparing: false
    property bool back: false    // 跳转以后可以返回
    property bool forward: false

    readonly property bool reading: file !== null && file.reading && !comparing
    readonly property bool writable: file !== null && !file.readOnly && !reading
    readonly property bool checked: file !== null && file.server !== "" && !reading && !comparing
    readonly property var list: file === null ? [] : [
        { on: reading && !file.readOnly, keys: "e", text: qsTr("编辑") },
        { on: writable, keys: "Ctrl+S", text: qsTr("保存") },
        { on: true, keys: "Ctrl+P", text: qsTr("按名称打开文件") },
        { on: true, keys: "Ctrl+W", text: qsTr("关闭这个文件") },
        { on: count > 1, keys: ["Ctrl+PgUp", "Ctrl+PgDown"], text: qsTr("换到旁边的文件") },
        { on: true, keys: "Ctrl+F", text: qsTr("查找") },
        { on: writable, keys: "Ctrl+H", text: qsTr("替换") },
        { on: !reading, keys: "Ctrl+G", text: qsTr("转到某一行") },
        { on: checked, keys: ["F12", "Ctrl+Click"], text: qsTr("转到定义") },
        { on: checked, keys: "Shift+F12", text: qsTr("列出引用它的地方") },
        { on: back, keys: "Alt+Left", text: qsTr("返回跳转以前的地方") },
        { on: forward, keys: "Alt+Right", text: qsTr("再到跳转以后的地方") },
        { on: checked, keys: "F8", text: qsTr("下一处错误") },
        { on: writable && checked, keys: "Ctrl+I", text: qsTr("列出能输入的") },
        { on: writable, keys: "Ctrl+/", text: qsTr("变成注释，或者变回来") },
        { on: writable, keys: "Ctrl+D", text: qsTr("再选中一个相同的，可以一起修改") },
        { on: writable, keys: ["Alt+Up", "Alt+Down"], text: qsTr("把这一行往上或往下移") },
        { on: !reading, keys: "F1", text: qsTr("列出编辑器的全部命令") }
    ].filter(s => s.on)
}
