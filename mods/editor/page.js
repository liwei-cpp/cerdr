// 网页中的部分：只管 Monaco。读写文件、标签页和提示由 Main.qml 负责，它调用 page 中的函数；
// 这里发生的事通过 host 告诉它。
"use strict";

let editor = null, host = null;
// 路径 → { model：内容，saved：保存时的编号，at：从哪里开始显示，view：离开时的样子，readOnly，
//         reported：告诉过 Main.qml 有没有修改，timer }
const files = new Map();

// 没有对应的语言时，借用相近的来着色
const similar = { qml: "javascript", jsonc: "json", zsh: "shell", bash: "shell", hh: "cpp", ixx: "cpp", cu: "cpp" };

const page = {
    // 打开一个文件，还不显示。text 是磁盘上的内容，unsaved 是还没有保存的内容，没有时为 null；
    // at 是以前的位置 { line, column, top }，没有时为 null
    open(path, text, unsaved, readOnly, at) {
        files.get(path)?.model.dispose();
        const uri = monaco.Uri.file(path);
        const model = monaco.editor.createModel(text, similar[path.split(".").pop().toLowerCase()], uri);
        const file = { model, saved: model.getAlternativeVersionId(), view: null, at, readOnly, reported: false, timer: 0 };
        files.set(path, file);
        // 作为一次修改，因此撤销后回到磁盘上的内容
        if (unsaved !== null) replace(model, unsaved);
        model.onDidChangeContent(() => changed(path, file));
        changed(path, file);
        // 有的文件混用几种换行符，Monaco 只能用一种
        if (!sameEnds(text)) host.mixed(path);
    },
    // 显示一个已经打开的文件，line 大于 0 时转到这一行，否则保持原来的位置
    show(path, line) {
        const file = files.get(path);
        if (!file) return;
        if (editor.getModel() !== file.model) {
            keepView();
            editor.setModel(file.model);
            if (file.view) editor.restoreViewState(file.view);
            if (document.hasFocus()) editor.focus();  // 前一个文件刚关闭时，编辑器会失去焦点
        }
        editor.updateOptions({ readOnly: file.readOnly });
        const at = line > 0 ? { line } : file.at;
        file.at = null;
        if (!at) return;
        const last = Math.min(at.line, file.model.getLineCount());
        editor.setPosition({ lineNumber: last, column: at.column || file.model.getLineFirstNonWhitespaceColumn(last) || 1 });
        if (at.top !== undefined) editor.setScrollTop(at.top);
        else editor.revealLineInCenter(last);
    },
    close(path) {
        const file = files.get(path);
        if (!file) return;
        clearTimeout(file.timer);
        files.delete(path);
        file.model.dispose();
    },
    // 请 Main.qml 保存。id 是内容的编号，保存成功后用它说明保存的是哪一个
    save(path) {
        const file = files.get(path);
        if (file) host.save(path, file.model.getValue(), file.model.getAlternativeVersionId());
    },
    saved(path, id) {
        const file = files.get(path);
        if (!file) return;
        file.saved = id;
        changed(path, file);
        host.saved(path);  // 这时已经知道期间有没有新的修改
    },
    // 换成磁盘上的新内容。可以撤销，因此自己的修改没有丢
    replace(path, text) {
        const file = files.get(path);
        if (!file) return;
        replace(file.model, text);
        file.saved = file.model.getAlternativeVersionId();
        changed(path, file);
    },
    style(font, size) {
        editor.updateOptions({ fontFamily: font, fontSize: size });
    },
};

function sameEnds(text) {
    const all = text.match(/\r\n|\r|\n/g) ?? [];
    return all.every(end => end === all[0] && end !== "\r");
}

// 只替换不同的部分，因此光标和滚动位置通常不变
function replace(model, text) {
    if (text.includes("\n")) {
        const { CRLF, LF } = monaco.editor.EndOfLineSequence;
        model.pushEOL(text.includes("\r\n") ? CRLF : LF);
    }
    const now = model.getValue(monaco.editor.EndOfLinePreference.LF), next = text.replace(/\r\n|\r/g, "\n");
    if (now === next) return;
    let from = 0, back = 0;
    const most = Math.min(now.length, next.length);
    while (from < most && now[from] === next[from]) ++from;
    while (back < most - from && now[now.length - 1 - back] === next[next.length - 1 - back]) ++back;
    // 不把由两个单元组成的字（例如表情）从中间分开
    if (from > 0 && /[\ud800-\udbff]/.test(now[from - 1])) --from;
    if (back > 0 && /[\udc00-\udfff]/.test(now[now.length - back])) --back;
    const place = offset => {
        const before = now.slice(0, offset);
        return { lineNumber: before.split("\n").length, column: offset - before.lastIndexOf("\n") };
    };
    const range = monaco.Range.fromPositions(place(from), place(now.length - back));
    model.pushStackElement();
    model.pushEditOperations([], [{ range, text: next.slice(from, next.length - back) }], () => null);
    model.pushStackElement();
}

function keepView() {
    for (const file of files.values()) if (file.model === editor.getModel()) file.view = editor.saveViewState();
}

// 告诉 Main.qml 有没有没保存的修改。内容稍后再给，让它在关闭窗口后还在；文件很大时少给几次
function changed(path, file) {
    const dirty = file.model.getAlternativeVersionId() !== file.saved;
    if (dirty !== file.reported) host.dirtyChanged(path, file.reported = dirty);
    clearTimeout(file.timer);
    if (!dirty) return;
    file.timer = setTimeout(() => host.unsaved(path, file.model.getValue()), file.model.getValueLength() < 200000 ? 200 : 1500);
}

let moved = 0;
function reportPlace() {
    clearTimeout(moved);
    moved = setTimeout(() => {
        for (const [path, file] of files) {
            const at = file.model === editor.getModel() && editor.getPosition();
            if (at) host.placeChanged(path, at.lineNumber, at.column, editor.getScrollTop());
        }
    }, 300);
}

function start(look) {
    // 语法检查以后由 cerdr 的语言支持提供。这里自带的不认识项目的设置，会报告并不存在的错误
    const all = monaco.languages, off = {
        completionItems: false, hovers: false, documentSymbols: false, definitions: false, references: false,
        documentHighlights: false, rename: false, diagnostics: false, documentRangeFormattingEdits: false,
        documentFormattingEdits: false, signatureHelp: false, onTypeFormattingEdits: false, codeActions: false,
        inlayHints: false, colors: false, foldingRanges: false, selectionRanges: false, links: false,
    };
    const script = monaco.typescript ?? all.typescript, css = monaco.css ?? all.css, html = monaco.html ?? all.html;
    for (const one of [script.typescriptDefaults, script.javascriptDefaults, css.cssDefaults, css.scssDefaults, css.lessDefaults,
                       html.htmlDefaults, html.handlebarDefaults, html.razorDefaults]) one.setModeConfiguration(off);
    (monaco.json ?? all.json).jsonDefaults.setModeConfiguration({ ...off, tokens: true });  // 着色也由它提供

    monaco.editor.defineTheme("cerdr", { base: "vs-dark", inherit: true, rules: [], colors: look.colors });
    editor = monaco.editor.create(document.getElementById("editor"), {
        theme: "cerdr", model: null, fontFamily: look.font, fontSize: look.size,
        automaticLayout: true, fixedOverflowWidgets: true, scrollBeyondLastLine: false, minimap: { enabled: false },
        readOnlyMessage: { value: "这个文件不能写入" },
        unicodeHighlight: { ambiguousCharacters: false },  // 中文的标点不是可疑字符
        unusualLineTerminators: "off",  // 不改动，也不询问
        dropIntoEditor: { enabled: false },
    });
    const { KeyMod: mod, KeyCode: key } = monaco;
    editor.addCommand(mod.CtrlCmd | key.KeyS, () => host.saveCurrent());
    editor.addCommand(mod.CtrlCmd | key.KeyW, () => host.closeFile());
    editor.addCommand(mod.CtrlCmd | key.PageDown, () => host.step(1));
    editor.addCommand(mod.CtrlCmd | key.PageUp, () => host.step(-1));
    editor.onDidChangeCursorPosition(reportPlace);
    editor.onDidScrollChange(reportPlace);
    // 面板得到焦点时，由编辑器接收输入
    window.addEventListener("focus", () => editor.focus());
    if (document.hasFocus()) editor.focus();
}

new QWebChannel(qt.webChannelTransport, channel => {
    host = channel.objects.host;
    window.addEventListener("error", e => host.failed(e.message));
    require.config({ paths: { vs: new URL("monaco/vs", location.href).href } });
    require(["vs/editor/editor.main"], () => host.look(look => {
        start(JSON.parse(look));
        host.ready();
    }), e => host.failed(String(e?.message ?? e)));
});
