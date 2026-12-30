import QtQuick
import Cerdr

// 语法检查：正在看的文件用哪个语言服务器，什么时候启动和结束，在它和网页（language.js）之间传话。
// 结果写在文件的 check 中，没有这种语言的支持时为 null。其中的 state 是：
//   starting  正在启动，还没有结果
//   ready     检查过，errors 和 warnings 是几处
//   missing   没有安装语言服务器
//   unbuilt   项目还没有编译过，不能检查
//   ended     意外结束，或者不能启动，由用户决定要不要再试
// program 是语言服务器的名称，help 是不能检查时给用户的说明。
Item {
    id: root
    required property Item panel
    required property Item page
    property var files: []
    property var current: null
    readonly property bool seen: panel.visible && page.ready

    visible: false
    onCurrentChanged: look()
    onSeenChanged: look()

    Connections {
        target: root.panel
        function onLanguageSaid(server, messages) { root.page.tell("heard", server, messages) }
        function onLanguageEnded(server, reason) {
            root.forget(server, file => {
                if (reason === "") file.check = null  // 断开了，以后再看这个文件时启动
                else root.note(file, "ended", qsTr("%1 意外结束了。").arg(file.check.program) + reason)
            })
        }
        // 用户可能刚刚在终端里安装或者编译过，也可能是 agent 改过别的文件
        function onActiveFocusChanged() {
            if (!root.panel.activeFocus || !root.seen) return
            root.look()
            root.page.tell("recheck")
        }
    }
    Connections {
        target: root.page
        function onReadyChanged() { if (!root.page.ready) root.stop() }
    }
    Timer {  // 有没保存的修改时网页不释放，但是也不用继续检查
        interval: root.page.releaseAfter
        running: !root.panel.visible && root.files.some(f => f.server !== "")
        onTriggered: root.stop()
    }

    // 为正在看的文件启动。以前不能检查时再试一次，除非是意外结束
    function look() {
        const file = current
        if (!seen || !file || file.server !== "" || file.asking || file.check?.state === "ended") return
        const language = Cerdr.language(file.path)
        if (!language) return file.check = null
        if (!file.check) note(file, "starting", "", language)
        file.asking = true
        panel.startLanguage(file.path, r => {
            if (!files.includes(file)) return r.server ? stopUnused(r.server) : undefined
            file.asking = false
            if (r.error === "" && !page.ready) return stopUnused(r.server)
            if (r.error === "") {
                file.server = r.server
                page.tell("check", file.path, r.server, r.root, language.id, language.unbuiltSign || "")
            } else if (r.code === "not_installed") note(file, "missing", qsTr("没有安装 %1，不能检查。可以这样安装：").arg(language.server[0]) + "\n" + (language.install || ""), language)
            else if (r.code === "not_built") note(file, "unbuilt", language.unbuilt || "", language)
            else if (!r.code) file.check = null  // 与后台程序断开了
            else note(file, "ended", r.error, language)
        })
    }
    function note(file, state, help, language, errors = 0, warnings = 0) {
        file.check = { state, help, errors, warnings, program: language ? language.server[0] : file.check.program }
    }
    // 网页报告检查的结果
    function checked(file, errors, warnings, unbuilt) {
        if (file.server === "") return
        const language = Cerdr.language(file.path)
        note(file, unbuilt ? "unbuilt" : "ready", unbuilt && language ? language.unbuilt || "" : "", language, errors, warnings)
    }
    // 重新启动这个文件的语言服务器
    function again(file) {
        const server = file.server
        if (server !== "") {
            forget(server, f => f.check = null)
            panel.stopLanguage(server)
        }
        file.check = null
        look()
    }
    // 不再使用它，每个用到它的文件各做一次 then
    function forget(server, then) {
        if (page.ready) page.tell("unheard", server)
        files.forEach(f => {
            if (f.server !== server) return
            f.server = ""
            then(f)
        })
    }
    function stopUnused(server) {
        if (server === "" || files.some(f => f.server === server)) return
        if (page.ready) page.tell("unheard", server)
        panel.stopLanguage(server)
    }
    function stop() {
        const all = files.map(f => f.server).filter((server, i, list) => server !== "" && list.indexOf(server) === i)
        all.forEach(server => {
            forget(server, f => f.check = null)
            panel.stopLanguage(server)
        })
    }
}
