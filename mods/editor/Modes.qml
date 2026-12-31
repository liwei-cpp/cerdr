import QtQuick
import Cerdr

// 选择编辑还是预览。只有 Markdown 文件可以预览，其它文件不占地方
ChoiceRow {
    property var file: null

    visible: file !== null && file.markdown
    height: visible ? 30 : 0
    width: visible ? implicitWidth : 0
    options: [{ value: false, text: qsTr("编辑"), name: "editorMode-0" }, { value: true, text: qsTr("预览"), name: "editorMode-1" }]
    value: file !== null && file.reading
}
