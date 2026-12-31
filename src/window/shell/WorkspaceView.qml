import QtQuick
import Cerdr
import Cerdr.Shell

// 一个工作区。切换走以后保持原样，只是不显示。
PanelArea {
    id: root

    required property Workspace workspace
    property PanelHost used: null     // 用户最近使用的面板，它关闭后自动变为空
    property PanelHost earlier: null  // 在它之前使用的

    property bool unusable: false     // used 中没有能用的 mod

    function use(host) {
        if (host === used) return
        earlier = used
        used = host
        unusable = !host.panel
    }
    Connections {
        target: root.used
        // 不能用的面板由用户点击后拿到键盘。重新加载以后，如果其中的 mod 不需要键盘，就还给之前的面板。
        // 只是换用别的 mod 时不还，换回来以后可以接着输入
        function onPanelChanged() {
            const loaded = root.unusable && root.used.panel
            root.unusable = !root.used.panel
            if (loaded && !root.used.panel.focusItem) root.used = root.earlier
        }
    }

    // 应当接收键盘输入的面板
    function activeHost() {
        const all = hosts()  // 刚关闭的面板可能还没有删除，不能把焦点交给它
        const seen = all.filter(h => !h.info.hidden)
        if (seen.includes(used)) return used
        // 它在标签页的后面时，用显示着的那一页
        const tabs = all.includes(used) ? used.info.tabs : []
        return seen.find(h => tabs.includes(h.info)) || seen[0] || null
    }

    // ---- 拖动 ----

    adjustable: true
    onResized: (path, sizes) => Shell.resize(workspace, path, sizes, () => root.resizing = null)

    property PanelInfo moving: null  // 正在拖动的面板
    property point pointer           // 鼠标的位置
    property var spot: null          // 松手后放到哪里：to 是另一个面板，为空时是整个工作区；edge 是哪一边
    property rect shadow             // 松手后的位置和大小，为空时不能放
    property bool given: false       // 按了 Esc，不再放下

    onDragged: (info, scene) => {
        if (given) return
        moving = info
        pointer = mapFromItem(null, scene.x, scene.y)
        const next = spotAt(pointer)
        if (JSON.stringify(next) === JSON.stringify(spot)) return
        spot = next
        shadow = Qt.rect(0, 0, 0, 0)
        if (!next) return
        // 放下后是什么样由后台决定，这里先问一问
        Shell.tryMove(info, next.to, next.edge, tree => {
            if (root.spot !== next || JSON.stringify(tree) === JSON.stringify(root.tree)) return
            root.shadow = root.arrange(tree).rects[info.id] || Qt.rect(0, 0, 0, 0)
        })
    }
    onDragEnded: dropped => {
        if (dropped && moving && spot && shadow.width > 0) {
            Shell.movePanel(moving, spot.to, spot.edge)
            moving.show()
        }
        stopMoving()
        given = false
    }
    function stopMoving() {
        moving = null
        spot = null
        shadow = Qt.rect(0, 0, 0, 0)
    }
    function panelAt(p) {
        return workspace.panels.items.find(x => {
            const r = places.rects[x.id]
            return r && !x.hidden && p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height
        })
    }
    function hostAt(scene) {  // 窗口中的这个位置上是哪个面板，没有时为空
        const info = panelAt(mapFromItem(null, scene.x, scene.y))
        return info ? hosts().find(h => h.info === info) || null : null
    }
    function nearest(edges) { return Object.keys(edges).reduce((a, b) => edges[b] < edges[a] ? b : a) }
    function spotAt(p) {
        const edges = { left: p.x, top: p.y, right: width - p.x, bottom: height - p.y }, edge = nearest(edges)
        if (edges[edge] < 0) return null
        if (edges[edge] < 16) return { to: "", edge: edge }
        const over = panelAt(p)
        if (!over || over === moving && moving.tabs.length === 0) return null
        const r = places.rects[over.id], x = (p.x - r.x) / r.width, y = (p.y - r.y) / r.height
        // 做同一件事的放到中间，排成标签页
        const same = over !== moving && over.function === moving.function && over.mod === moving.mod && !over.tabs.includes(moving)
        if (same && Math.abs(x - 0.5) < 0.2 && Math.abs(y - 0.5) < 0.2) return { to: over.id, edge: "center" }
        return { to: over.id, edge: nearest({ left: x, top: y, right: 1 - x, bottom: 1 - y }) }
    }

    image: Shell.images.workspace || null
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
    Rectangle {
        parent: root  // 否则在面板的下面
        objectName: "shadow"
        visible: root.shadow.width > 0
        z: 1
        x: root.shadow.x
        y: root.shadow.y
        width: root.shadow.width
        height: root.shadow.height
        color: Qt.alpha(Cerdr.theme.accent, 0.25)
        border { width: 2; color: Cerdr.theme.accent }
    }
    Rectangle {  // 跟着鼠标的名字
        parent: root
        objectName: "movingName"
        visible: root.moving !== null
        z: 2
        x: Math.min(root.pointer.x + 12, root.width - width - 4)
        y: Math.min(root.pointer.y + 12, root.height - height - 4)
        width: Math.min(240, name.implicitWidth + 20)
        height: 26
        radius: 4
        color: Cerdr.theme.raised
        border { width: 1; color: Cerdr.theme.border }
        Text {
            id: name
            anchors { fill: parent; leftMargin: 10; rightMargin: 10 }
            verticalAlignment: Text.AlignVCenter
            text: root.moving ? root.moving.title : ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Cerdr.theme.text
            font.pixelSize: Cerdr.theme.smallFontSize
        }
    }
    Shortcut {
        enabled: root.moving !== null
        sequence: "Escape"
        onActivated: {
            root.given = true
            root.stopMoving()
        }
    }
}
