"use strict";
// 笔记的预览，由 Main.qml 用 tell 调用
const page = {
    // folder 是笔记所在的目录，base 是它的网址。line 大于等于 0 时使这一行在最上面，否则停在原来的地方
    show(text, folder, base, line) {
        view.show(text, folder, base);
        if (line >= 0) view.scrollTo(line);
    },
};
let view;

new QWebChannel(qt.webChannelTransport, ({ objects: { host, cerdr } }) => {
    window.addEventListener("error", e => cerdr.failed(e.message));
    if (!MarkdownView.available()) return host.cannotRead();
    const reader = document.getElementById("reader");
    view = new MarkdownView(reader, link => host.follow(link.url ?? "", link.path ?? "", link.line ?? 0), () => cerdr.find());
    document.addEventListener("keydown", e => {
        if (e.code !== "KeyE" || e.ctrlKey || e.metaKey || e.shiftKey || e.altKey) return;
        e.preventDefault();
        // 全部看得见时没有“现在的位置”
        host.edit(reader.scrollHeight > reader.clientHeight ? Math.max(1, Math.round(view.topLine())) : 0);
    });
    window.addEventListener("focus", () => reader.focus());
    if (document.hasFocus()) reader.focus();
    cerdr.ready();
});
