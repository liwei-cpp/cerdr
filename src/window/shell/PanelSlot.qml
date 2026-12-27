import QtQuick
import Cerdr
import Cerdr.Shell

// 一个面板的位置，内容和标题栏由 PanelHost 加载。
Rectangle {
    id: slot

    required property PanelInfo panel
    readonly property alias host: loader
    property bool movable: false  // 可以抓住标题栏拖到别处

    signal dragged(PanelInfo info, point scene)
    signal dragEnded(bool dropped)

    color: Cerdr.theme.background

    PanelHost {
        id: loader
        anchors { fill: parent; topMargin: bar.height }
        info: slot.panel  // 不能只写 panel，那是 PanelHost 自己的属性
        onCloseRequested: Shell.closePanel(slot.panel)
        onRestartRequested: Shell.restartPanel(slot.panel)
        onFailed: message => Cerdr.notify(message)
        substitute: unusable
        Unusable {
            id: unusable
            anchors.fill: parent
            host: loader
        }
    }
    // 高度由标题栏自己决定
    Loader {
        id: bar
        active: slot.panel.titled
        width: parent.width
        height: item && item.panel ? item.panel.implicitHeight : 0
        sourceComponent: PanelHost { info: Shell.bar(slot.panel) }

        DragHandler {
            id: drag
            property PanelInfo grabbed: null
            property bool dropped: true
            enabled: slot.movable
            target: null
            cursorShape: Qt.ClosedHandCursor
            onActiveChanged: {
                if (!active) return slot.dragEnded(dropped)
                const at = centroid.pressPosition, own = bar.item.panel
                dropped = true
                grabbed = own && own.panelAt ? own.panelAt(at.x, at.y) : slot.panel  // 标签页上按住的不一定是正在显示的
            }
            onCanceled: dropped = false
            onCentroidChanged: if (active && grabbed) slot.dragged(grabbed, centroid.scenePosition)
        }
    }
    // layout 指定的、画在上层的 mod，例如运行时的动画。整个窗口共用的面板没有
    Repeater {
        model: slot.panel.workspace ? Shell.covers : []
        PanelHost {
            required property string modelData
            covering: Qt.size(slot.width, slot.height)
            info: Shell.cover(slot.panel, modelData)
        }
    }
}
