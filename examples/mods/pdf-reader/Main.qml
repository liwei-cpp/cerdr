import QtQuick
import QtQuick.Dialogs
import QtQuick.Pdf
import Cerdr

// 示例：PDF 阅读器。需要系统中有 Qt PDF（Fedora 的 qt6-qtpdf）。
// 安装：mkdir -p ~/.config/cerdr/mods && cp -r examples/mods/pdf-reader ~/.config/cerdr/mods/
Panel {
    id: root
    objectName: "pdfReader"

    readonly property int page: view.currentPage + 1
    readonly property int pages: document.status === PdfDocument.Ready ? document.pageCount : 0
    property int wanted: 0  // 打开以后要去的页，到达之前不记录位置

    title: file ? file.split("/").pop() : ""
    focusItem: keys
    shortcuts: [
        { keys: ["PgUp", "PgDown"], text: qsTr("上一页和下一页") },
        { keys: ["Home", "End"], text: qsTr("第一页和最后一页") },
        { keys: ["+", "-"], text: qsTr("放大和缩小") },
        { keys: "o", text: qsTr("打开另一个文件") }
    ]

    // 重新打开窗口后回到原来的位置，否则按调用者的要求打开
    Component.onCompleted: {
        if (savedState) openFile(savedState.file, savedState.page)
        else if (input.file) openFile(input.file, input.page)
    }
    onInputChanged: if (input.file) openFile(input.file, input.page)
    onPageChanged: if (pages > 0 && wanted === 0) savedState = { file: file, page: page }

    function openFile(path, page) {
        wanted = page || 1
        if (path === file && pages > 0) return go()
        file = path
        document.source = "file://" + path.split("/").map(encodeURIComponent).join("/")
    }
    function go() {
        fitWidth(1.5)  // 窗口很宽时不放得过大
        show(Math.min(wanted, pages) - 1)
        wanted = 0
        savedState = { file: file, page: page }
    }
    // 对齐到这一页的开头。goToPage 会保留原来的偏移，可能停在前一页
    function show(index) { view.goToLocation(index, Qt.point(0, 0), 0) }
    function move(step) {
        const to = Math.max(0, Math.min(pages - 1, view.currentPage + step))
        if (pages > 0 && to !== view.currentPage) show(to)
    }
    function fitWidth(limit) {
        const margin = 40  // 包括滚动条
        scaleTo(Math.min(limit, Math.max(50, view.width - margin) / document.maxPageWidth))
    }
    function zoom(factor) { scaleTo(Math.max(0.2, Math.min(6, view.renderScale * factor))) }
    function scaleTo(scale) {
        view.renderScale = scale
        // PdfMultiPageView 缩小后仍使用原来的列宽，页面会偏到右边，需要再排列一次
        for (const child of view.children) if (child.forceLayout) child.forceLayout()
    }

    PdfDocument {
        id: document
        // 稍后再定位，这时 view 还没有得到页面的大小
        onStatusChanged: status => { if (status === PdfDocument.Ready) Qt.callLater(root.go) }
    }
    FileDialog {
        id: dialog
        title: qsTr("打开 PDF")
        nameFilters: [qsTr("PDF 文件 (*.pdf)")]
        currentFolder: "file://" + (root.workspace ? root.workspace.folder : "")
        onAccepted: root.openFile(decodeURIComponent(selectedFile.toString().replace("file://", "")), 1)
    }

    Rectangle {
        anchors.fill: parent
        color: Cerdr.theme.background
    }
    Item {
        id: keys
        Keys.onPressed: e => {
            e.accepted = true
            switch (e.key) {
            case Qt.Key_PageDown: case Qt.Key_Right: case Qt.Key_Down: case Qt.Key_Space: return root.move(1)
            case Qt.Key_PageUp: case Qt.Key_Left: case Qt.Key_Up: return root.move(-1)
            case Qt.Key_Home: return root.move(-root.pages)
            case Qt.Key_End: return root.move(root.pages)
            case Qt.Key_Plus: case Qt.Key_Equal: return root.zoom(1.2)
            case Qt.Key_Minus: return root.zoom(1 / 1.2)
            case Qt.Key_O: return dialog.open()
            }
            e.accepted = false
        }
    }

    component Action: Rectangle {
        property alias text: label.text
        signal pressed
        width: label.implicitWidth + 16
        height: 24
        radius: 4
        color: hover.hovered ? Cerdr.theme.raised : "transparent"
        HoverHandler { id: hover }
        TapHandler { onTapped: parent.pressed() }
        Text {
            id: label
            anchors.centerIn: parent
            color: Cerdr.theme.text
            font.pixelSize: Cerdr.theme.smallFontSize
        }
    }
    Rectangle {
        id: bar
        width: parent.width
        height: 32
        color: Cerdr.theme.sidebar
        Row {
            anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
            spacing: 2
            Action { text: qsTr("打开…"); onPressed: dialog.open() }
            Action { text: "‹"; visible: root.pages > 0; onPressed: root.move(-1) }
            Text {
                visible: root.pages > 0
                anchors.verticalCenter: parent.verticalCenter
                text: root.page + " / " + root.pages
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            Action { text: "›"; visible: root.pages > 0; onPressed: root.move(1) }
        }
        Row {
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
            visible: root.pages > 0
            spacing: 2
            Action { text: "−"; onPressed: root.zoom(1 / 1.2) }
            Action { text: "+"; onPressed: root.zoom(1.2) }
            Action { text: qsTr("适合宽度"); onPressed: root.fitWidth(6) }
        }
    }
    PdfMultiPageView {
        id: view
        anchors { fill: parent; topMargin: bar.height }
        clip: true
        document: document
    }
    Text {
        visible: root.pages === 0
        anchors.centerIn: parent
        width: Math.min(implicitWidth, parent.width - 40)
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        text: document.status === PdfDocument.Error ? qsTr("无法打开 %1：%2").arg(root.file).arg(document.error)
            : root.file ? "" : qsTr("按 O 打开一个 PDF 文件")
        textFormat: Text.PlainText
        color: document.status === PdfDocument.Error ? Cerdr.theme.error : Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
