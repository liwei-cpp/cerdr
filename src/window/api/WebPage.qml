import QtQuick
import QtWebChannel
import QtWebEngine
import Cerdr

// 在 mod 里显示它自己的一个网页，例如编辑器。网页是另一个进程，要占用不少内存，因此第一次看见时才建立
// （只要建立了，没有内容也会启动进程），看不见一段时间以后删除；意外结束后重新建立。
//
// 网页中的脚本用 qwebchannel.js 连接，得到两个对象：host 是 mod 提供的；cerdr 有 ready()（准备好了，
// 之后 tell 才会执行）和 failed(说明)。
FocusScope {
    id: root

    required property url page        // 只显示这一个网页
    property QtObject host: null      // 网页可以调用其中的函数
    property bool clipboard: false    // 网页中的脚本可以读写剪贴板
    property bool keep: false         // 现在不能释放，例如其中有没保存的内容
    property int releaseAfter: 5 * 60 * 1000  // 看不见这么多毫秒以后释放
    property bool ready: false        // 网页准备好了，不要修改
    property bool broken: false       // 多次意外结束，已经不再重新建立，不要修改
    readonly property Item view: loader.item  // 其中的 WebEngineView，现在没有时为空

    signal restarted()                // 网页是重新建立的，里面是空的，要重新交给它内容
    signal failed(string message)     // 网页中的脚本出错

    // 执行网页中的 page.<what>(…)。还没有准备好时先记下，准备好以后依次执行
    function tell(what, ...values) {
        const code = "page." + what + "(" + values.map(v => JSON.stringify(v)).join(",") + ")"
        if (ready) view.runJavaScript(code)
        else own.waiting.push(code)
    }

    Component.onCompleted: own.look()
    onVisibleChanged: own.look()

    QtObject {
        id: own
        property bool used: false   // 建立过
        property int crashes: 0
        property var waiting: []

        function look() {
            if (!root.visible || loader.active || root.broken) return
            const again = used
            used = true
            if (again) waiting = []  // 期间记下的由 restarted 重新交给它
            loader.active = true
            if (again) root.restarted()
        }
        function stop() {
            root.ready = false
            waiting = []
            loader.active = false
        }
    }
    Timer {
        interval: root.releaseAfter
        running: !root.visible && root.ready && !root.keep
        onTriggered: own.stop()
    }
    QtObject {
        id: door
        function ready() {
            root.ready = true
            const all = own.waiting
            own.waiting = []
            all.forEach(code => root.view.runJavaScript(code))
        }
        function failed(message) { root.failed(message) }
    }
    Loader {
        id: loader
        anchors.fill: parent
        active: false
        focus: true
        sourceComponent: WebEngineView {
            focus: true
            backgroundColor: Qt.alpha(Cerdr.theme.background, 1)
            webChannel: WebChannel { id: channel }
            settings {
                focusOnNavigationEnabled: false
                javascriptCanAccessClipboard: root.clipboard
                javascriptCanPaste: root.clipboard
            }
            Component.onCompleted: {
                channel.registerObjects(root.host ? { cerdr: door, host: root.host } : { cerdr: door })
                url = root.page
            }
            // 拖进来的文件和其中的链接不能代替这个网页，网址交给 cerdr 打开
            onNavigationRequested: r => { if (String(r.url) !== String(root.page)) r.reject() }
            onNewWindowRequested: r => Cerdr.trigger("click.url", { url: String(r.requestedUrl) })
            onContextMenuRequested: r => r.accepted = true  // 浏览器的菜单在这里没有用处
            onRenderProcessTerminated: {
                own.stop()
                if (++own.crashes > 3) root.broken = true
                else Qt.callLater(own.look)
            }
        }
    }
}
