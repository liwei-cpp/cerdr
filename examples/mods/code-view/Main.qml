import QtQuick
import Cerdr
import CodeView

// 示例：带有 C++ 动态库的 mod。查看代码，关键字、字符串和注释用不同的颜色。
// 安装前先编译，见 CMakeLists.txt。按住 Ctrl 点击终端里的文件名（例如 main.cpp:12）打开。
Panel {
    id: root
    objectName: "codeView"

    property string file: ""
    property string problem: qsTr("按住 Ctrl 点击终端里的代码文件名打开")

    title: file ? file.split("/").pop() : ""
    focusItem: code

    Component.onCompleted: if (input.file) open()
    onInputChanged: if (input.file) open()

    function open() {
        const path = input.file, line = input.line || 1
        exec({ argv: ["cat", "--", path] }, r => {
            if (path !== input.file) return  // 又打开了另一个
            problem = r.error || (r.code !== 0 ? r.err.trim() : r.truncated ? qsTr("文件太大") : "")
            file = path
            code.text = problem ? "" : r.out
            show(line)
        })
    }
    function show(line) {
        let at = 0
        for (let i = 1; i < line; i++) {
            const next = code.text.indexOf("\n", at)
            if (next < 0) break
            at = next + 1
        }
        code.cursorPosition = at
        // 目标放在上方三分之一处
        view.contentY = Math.max(0, Math.min(code.height - view.height, code.positionToRectangle(at).y - view.height / 3))
        code.forceActiveFocus()
    }

    Rectangle { anchors.fill: parent; color: Cerdr.theme.background }
    Highlighter {
        target: code.textDocument
        file: root.file
        keyword: "#c792ea"
        string: "#a5d6a7"
        number: "#f0a868"
        comment: Cerdr.theme.textDim
    }
    Flickable {
        id: view
        anchors.fill: parent
        clip: true
        contentWidth: code.x + code.width
        contentHeight: code.height
        boundsBehavior: Flickable.StopAtBounds

        Rectangle {
            visible: !root.problem
            y: code.y + code.cursorRectangle.y
            width: Math.max(view.width, view.contentWidth)
            height: code.cursorRectangle.height
            color: Cerdr.theme.selected
        }
        Text {
            id: numbers
            visible: !root.problem
            width: 56
            topPadding: 6
            rightPadding: 14
            horizontalAlignment: Text.AlignRight
            text: Array.from({ length: code.lineCount }, (_, i) => i + 1).join("\n")
            color: Cerdr.theme.textDim
            font: code.font
        }
        TextEdit {
            id: code
            objectName: "code"
            x: numbers.width
            topPadding: 6
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            color: Cerdr.theme.text
            selectionColor: Cerdr.theme.accent
            font { family: Cerdr.theme.terminalFont; pixelSize: Cerdr.theme.fontSize }
        }
    }
    Text {
        visible: root.problem
        anchors.centerIn: parent
        width: Math.min(implicitWidth, parent.width - 24)
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: root.problem
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
