import QtQuick
import Cerdr
import Cerdr.Shell

// 一个工作区。切换走以后保持原样，只是不显示。
PanelArea {
    id: root

    required property Workspace workspace
    property PanelHost used: null  // 用户最近使用的面板，它关闭后自动变为空

    // 应当接收键盘输入的面板
    function activeHost() {
        const all = hosts()  // 刚关闭的面板可能还没有删除，不能把焦点交给它
        const seen = all.filter(h => !h.info.hidden)
        if (seen.includes(used)) return used
        // 它在标签页的后面时，用显示着的那一页
        const tabs = all.includes(used) ? used.info.tabs : []
        return seen.find(h => tabs.includes(h.info)) || seen[0] || null
    }

    model: workspace.panels
    tree: workspace.tree
    visible: Cerdr.workspaces.current === workspace

    Text {
        visible: root.workspace.panels.count === 0
        anchors.centerIn: parent
        text: qsTr("这个工作区里没有打开的面板")
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
