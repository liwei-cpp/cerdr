// 网页中的部分：只管 Monaco 和 Markdown 的预览，语法检查在 language.js 中，跳转在 jump.js 中，补全在 complete.js 中。读写文件、标签页和提示由 Main.qml 负责，它调用 page 中的函数；
// 这里发生的事通过 host 告诉它。
"use strict";

let editor = null;
let host = null, cerdr = null;  // Main.qml 中的 host，和 WebPage 的
let comparison = null;  // 正在对比时：{ path, editor, original：别处的内容 }
let preview = null;     // 显示预览的 MarkdownView，第一次预览时建立
let reading = null;     // 正在预览的文件
// 路径 → { model：内容，saved：保存时的编号，at：从哪里开始显示，view：离开时的样子，readOnly，
//         readAt：预览时最上面是第几行，reported：告诉过 Main.qml 有没有修改，replacing：正在换成磁盘上的内容，timer }
const files = new Map();

// 没有对应的语言时，借用相近的来着色
const similar = { qml: "javascript", jsonc: "json", zsh: "shell", bash: "shell", hh: "cpp", ixx: "cpp", cu: "cpp" };

// 着色用的语言，不认识时由 Monaco 按文件名决定。没有扩展名的头文件（例如 <vector>）与跳过来的文件 via 相同
function languageOf(path, via) {
    const ending = file => file.split("/").pop().split(".").slice(1).pop()?.toLowerCase(), own = ending(path);
    if (own || !via) return similar[own];
    return similar[ending(via)] ?? monaco.languages.getLanguages().find(l => l.extensions?.includes("." + ending(via)))?.id;
}

const page = {
    // 打开一个文件，还不显示。text 是磁盘上的内容，unsaved 是还没有保存的内容，没有时为 null；
    // at 是以前的位置 { line, column, top, read }，没有时为 null；via 见 languageOf
    open(path, text, unsaved, readOnly, at, via) {
        uncheck(path);
        files.get(path)?.model.dispose();
        const model = modelFor(path, text, via);
        const file = { path, model, saved: model.getAlternativeVersionId(), view: null, at, readOnly, reported: false, timer: 0 };
        files.set(path, file);
        // 作为一次修改，因此撤销后回到磁盘上的内容
        if (unsaved !== null) replace(model, unsaved);
        model.onDidChangeContent(() => changed(path, file));
        changed(path, file);
        // 有的文件混用几种换行符，Monaco 只能用一种
        if (!sameEnds(text)) host.mixed(path);
    },
    // 显示一个已经打开的文件，转到 to（{ line, column }，没有 column 时是这一行的开头），为 null 时保持原来的位置。
    // read 表示预览，base 是文件所在目录的网址，用来找其中的图片
    show(path, to, read, base) {
        const file = files.get(path);
        if (!file) return;
        page.endCompare();
        endReading();
        if (editor.getModel() !== file.model) {
            keepView();
            editor.setModel(file.model);
            if (file.view) editor.restoreViewState(file.view);
            if (document.hasFocus()) editor.focus();  // 前一个文件刚关闭时，编辑器会失去焦点
        }
        editor.updateOptions({ readOnly: file.readOnly });
        const at = to ?? file.at;
        file.at = null;
        if (at) goTo(file, at);
        if (read) startReading(file, base, to ? 0 : at?.read ?? file.readAt ?? topLine(), to?.line ?? 0);
        else if (file.readAt !== undefined) keepReadingPlace(file, Boolean(to));
        reportPlace();
        arrive();
    },
    // 在光标处插入，例如粘贴的图片。期间换到了别的文件时，插入到原来的地方
    insert(path, text) {
        const file = files.get(path), shown = shownEditor();
        if (!file) return;
        if (shown.getModel() !== file.model) return void file.model.pushEditOperations([], [{ range: file.pasteAt, text }], () => null);
        shown.pushUndoStop();
        shown.executeEdits("cerdr", [{ range: shown.getSelection(), text, forceMoveMarkers: true }]);
        shown.pushUndoStop();
    },
    close(path) {
        const file = files.get(path);
        if (!file) return;
        if (reading === file) endReading();
        uncheck(path);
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
        clientOf(path)?.saved(path);
        host.saved(path);  // 这时已经知道期间有没有新的修改
    },
    // 换成磁盘上的新内容。用户改过时不换，除非 force。可以撤销，因此自己的修改没有丢
    replace(path, text, version, force) {
        const file = files.get(path);
        if (!file) return;
        if (!force && isDirty(file)) return host.conflict(path, version);
        file.replacing = true;
        const back = reading === file ? holdReading() : file.model === editor.getModel() && !comparison ? holdView(editor) : null;
        replace(file.model, text);
        back?.();
        file.replacing = false;
        file.saved = file.model.getAlternativeVersionId();
        changed(path, file);
        host.taken(path, version);
    },
    // 与别处的内容 text 对比，右边或者绿色的是用户的，可以直接修改。已经在对比时只换别处的内容
    compare(path, text) {
        const file = files.get(path);
        if (!file || file.model !== editor.getModel()) return;
        if (comparison) return comparison.original.setValue(text);
        const place = document.getElementById("comparison");
        place.hidden = false;
        document.getElementById("editor").style.visibility = "hidden";
        const original = monaco.editor.createModel(text, file.model.getLanguageId());
        const both = monaco.editor.createDiffEditor(place, {
            ...options(), readOnly: file.readOnly, ignoreTrimWhitespace: false, hideUnchangedRegions: { enabled: true },
        });
        comparison = { path, editor: both, original };
        both.setModel({ original, modified: file.model });
        const first = both.onDidUpdateDiff(() => { first.dispose(); both.revealFirstDiff(); });
        if (document.hasFocus()) both.getModifiedEditor().focus();
    },
    endCompare() {
        if (!comparison) return;
        const { editor: both, original } = comparison, at = both.getModifiedEditor().getPosition();
        comparison = null;
        both.dispose();
        original.dispose();
        document.getElementById("comparison").hidden = true;
        document.getElementById("editor").style.visibility = "";
        if (at) editor.setPosition(at);
        if (at) editor.revealPositionInCenterIfOutsideViewport(at);
        if (document.hasFocus()) editor.focus();
    },
};

// 用户正在用的编辑器，对比时是右边的
function shownEditor() { return comparison?.editor.getModifiedEditor() ?? editor; }

// 剪贴板里是图片时，不由 Monaco 粘贴。host.image 说明现在能不能粘贴图片
function pasteImage(e) {
    const shown = shownEditor(), file = [...files.values()].find(f => f.model === shown.getModel());
    if (reading || !file || !host.image || !shown.hasTextFocus()) return;
    e.preventDefault();
    e.stopImmediatePropagation();
    file.pasteAt = shown.getSelection();
    host.pasteImage(file.path);
}

function goTo(file, at) {
    const last = Math.min(at.line, file.model.getLineCount());
    editor.setPosition({ lineNumber: last, column: at.column || file.model.getLineFirstNonWhitespaceColumn(last) || 1 });
    if (at.top !== undefined) editor.setScrollTop(at.top);
    else editor.revealLineInCenterIfOutsideViewport(last);
}

// ---- 预览 ----
// 编辑器留在下面，因此切换回来时撤销的内容还在

// 编辑器最上面显示的是第几行，可以是小数。没有滚动过时是 0
function topLine() {
    const y = editor.getScrollTop(), first = editor.getVisibleRanges()[0]?.startLineNumber ?? 1;
    return y <= 0 ? 0 : first + (y - editor.getTopForLineNumber(first)) / editor.getOption(monaco.editor.EditorOption.lineHeight);
}

// top 是最上面显示的行；line 大于 0 时改为转到这一行，留出上面的几行
function startReading(file, base, top, line) {
    const place = document.getElementById("reader");
    if (!MarkdownView.available()) return host.cannotRead(file.path);
    preview ??= new MarkdownView(place, link => host.follow(link.url ?? "", link.path ?? "", link.line ?? 0), () => cerdr.find());
    reading = file;
    file.base = base;
    place.hidden = false;
    document.getElementById("editor").style.visibility = "hidden";
    showReading();
    if (line > 0) preview.scrollTo(line, place.clientHeight / 5);
    else preview.scrollTo(top);
    if (document.hasFocus()) place.focus();
}
function showReading() { preview.show(reading.model.getValue(), reading.path.replace(/\/[^/]*$/, ""), reading.base); }

function endReading() {
    if (!reading) return;
    reading.readAt = preview.topLine();
    reading = null;
    document.getElementById("reader").hidden = true;
    document.getElementById("editor").style.visibility = "";
    if (document.hasFocus()) editor.focus();
}

// 预览过，现在编辑：停在同一处，光标也在看得见的地方。moved 表示已经转到了指定的行
function keepReadingPlace(file, moved) {
    const line = Math.min(file.readAt, file.model.getLineCount()), whole = Math.max(1, Math.floor(line));
    file.readAt = undefined;
    if (moved) return;
    editor.setScrollTop(line <= 0 ? 0 : editor.getTopForLineNumber(whole) + (line - whole) * editor.getOption(monaco.editor.EditorOption.lineHeight));
    const seen = editor.getVisibleRanges()[0], at = editor.getPosition().lineNumber;
    if (seen && (at < seen.startLineNumber || at > seen.endLineNumber)) editor.setPosition({ lineNumber: Math.ceil(line) || 1, column: 1 });
}

// 与 holdView 相同，用于预览
function holdReading() {
    const { model } = reading, top = preview.topLine(), line = Math.min(Math.max(1, Math.floor(top)), model.getLineCount());
    const [mark] = model.deltaDecorations([], [{ range: new monaco.Range(line, 1, line, 1), options: { stickiness: 1 } }]);
    return () => {
        const now = model.getDecorationRange(mark)?.startLineNumber ?? line;
        model.deltaDecorations([mark], []);
        showReading();
        preview.scrollTo(top <= 0 ? 0 : now + top - line);
    };
}

function sameEnds(text) {
    const all = text.match(/\r\n|\r|\n/g) ?? [];
    return all.every(end => end === all[0] && end !== "\r");
}

// 只替换不同的几处，因此光标在的文字没有变时，光标也不动
function replace(model, text) {
    if (text.includes("\n")) {
        const { CRLF, LF } = monaco.editor.EndOfLineSequence;
        model.pushEOL(text.includes("\r\n") ? CRLF : LF);
    }
    const now = model.getValue(monaco.editor.EndOfLinePreference.LF), next = text.replace(/\r\n|\r/g, "\n");
    if (now === next) return;
    const nowLines = linesOf(now), nextLines = linesOf(next), nowAt = starts(nowLines), nextAt = starts(nextLines);
    const place = offset => {  // 第 offset 个字在哪里
        let low = 0, high = nowAt.length - 1;
        while (low < high) {
            const middle = (low + high + 1) >> 1;
            if (nowAt[middle] <= offset) low = middle; else high = middle - 1;
        }
        // 最后一行没有换行时，末尾仍在这一行
        if (low === nowLines.length && low > 0 && !now.endsWith("\n")) --low;
        return { lineNumber: low + 1, column: offset - nowAt[low] + 1 };
    };
    const edits = [];
    for (const [a, aEnd, b, bEnd] of differences(nowLines, nextLines)) {
        let from = nowAt[a], to = nowAt[aEnd], start = nextAt[b], end = nextAt[bEnd];
        // 同一处中，前后相同的文字也不动
        while (from < to && start < end && now[from] === next[start]) ++from, ++start;
        while (from < to && start < end && now[to - 1] === next[end - 1]) --to, --end;
        // 不把由两个单元组成的字（例如表情）从中间分开
        if (from > nowAt[a] && /[\ud800-\udbff]/.test(now[from - 1])) --from, --start;
        if (to < nowAt[aEnd] && /[\udc00-\udfff]/.test(now[to])) ++to, ++end;
        edits.push({ range: monaco.Range.fromPositions(place(from), place(to)), text: next.slice(start, end) });
    }
    model.pushStackElement();
    model.pushEditOperations([], edits, () => null);
    model.pushStackElement();
}

// 每一行带着它的换行
function linesOf(text) { return text.match(/[^\n]*\n|[^\n]+$/g) ?? []; }

// 每一行从第几个字开始，最后多一项是总长度
function starts(lines) {
    const at = [0];
    for (const line of lines) at.push(at[at.length - 1] + line.length);
    return at;
}

// 两组行有哪几处不同，每处是 [a 从, a 到, b 从, b 到]。用 Myers 的方法找最少的改动；
// 不同的太多时会很慢，这时除去首尾相同的，中间整个算一处
const kMostChanges = 1000;
function differences(a, b) {
    let head = 0, tail = 0;
    const most = Math.min(a.length, b.length);
    while (head < most && a[head] === b[head]) ++head;
    while (tail < most - head && a[a.length - 1 - tail] === b[b.length - 1 - tail]) ++tail;
    const n = a.length - head - tail, m = b.length - head - tail;
    if (n === 0 || m === 0) return n + m > 0 ? [[head, head + n, head, head + m]] : [];
    const limit = Math.min(n + m, kMostChanges), middle = limit + 1;
    let reach = new Int32Array(2 * middle + 1);  // 每条对角线上走到了哪里
    const steps = [];
    for (let d = 0; d <= limit; ++d) {
        steps.push(reach.slice(middle - d - 1, middle + d + 2));
        for (let k = -d; k <= d; k += 2) {
            const down = k === -d || (k !== d && reach[middle + k - 1] < reach[middle + k + 1]);
            let x = down ? reach[middle + k + 1] : reach[middle + k - 1] + 1;
            while (x < n && x - k < m && a[head + x] === b[head + x - k]) ++x;
            reach[middle + k] = x;
            if (x >= n && x - k >= m) return trace(steps, n, m, head);
        }
    }
    return [[head, head + n, head, head + m]];
}

// 从终点往回，合并相邻的改动
function trace(steps, x, y, head) {
    const found = [];
    for (let d = steps.length - 1; d > 0; --d) {
        const reach = steps[d], middle = d + 1, k = x - y;
        const down = k === -d || (k !== d && reach[middle + k - 1] < reach[middle + k + 1]);
        const before = down ? k + 1 : k - 1, fromX = reach[middle + before], fromY = fromX - before;
        const toX = down ? fromX : fromX + 1, toY = down ? fromY + 1 : fromY;
        const last = found[found.length - 1];
        if (last && last[0] === head + toX && last[2] === head + toY) last[0] = head + fromX, last[2] = head + fromY;
        else found.push([head + fromX, head + toX, head + fromY, head + toY]);
        x = fromX, y = fromY;
    }
    return found.reverse();
}

// 记住最上面显示的是哪一行。返回的函数使它回到原来的地方，即使上面增加或减少了几行
function holdView(shown) {
    const model = shown.getModel(), first = shown.getVisibleRanges()[0]?.startLineNumber ?? 1;
    if (shown.getScrollTop() <= 0) return () => {};
    const off = shown.getScrollTop() - shown.getTopForLineNumber(first);
    const [mark] = model.deltaDecorations([], [{ range: new monaco.Range(first, 1, first, 1), options: { stickiness: 1 } }]);
    return () => {
        const line = model.getDecorationRange(mark)?.startLineNumber ?? first;
        model.deltaDecorations([mark], []);
        shown.setScrollTop(shown.getTopForLineNumber(line) + off);
    };
}

function keepView() {
    for (const file of files.values()) if (file.model === editor.getModel()) file.view = editor.saveViewState();
}

function isDirty(file) { return file.model.getAlternativeVersionId() !== file.saved; }

// 告诉 Main.qml 有没有没保存的修改。内容稍后再给，让它在关闭窗口后还在；文件很大时少给几次
function changed(path, file) {
    if (file.replacing) return;
    const dirty = isDirty(file);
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
            if (at) host.placeChanged(path, at.lineNumber, at.column, editor.getScrollTop(), reading === file ? preview.topLine() : -1);
        }
    }, 300);
}

// cerdr 的主题，见 WebPage
function look() {
    const all = getComputedStyle(document.documentElement), value = name => all.getPropertyValue("--" + name).trim();
    return { font: value("terminalFont"), size: parseFloat(value("terminalFontSize")), dark: value("dark") === "1",
             color: name => value(name).slice(0, 7) };  // 不要透明度，否则代码看不清
}

// 已经在用时，重新定义以后立即生效
function applyColors() {
    const { dark, color } = look();
    monaco.editor.defineTheme("cerdr", { base: dark ? "vs-dark" : "vs", inherit: true, rules: [], colors: {
        "editor.background": color("background"), "editor.foreground": color("text"),
        "editorGutter.background": color("background"), "editorWidget.background": color("popup"),
        "editorWidget.border": color("border"), "menu.background": color("popup"), "focusBorder": color("accent"),
        "editorError.foreground": color("error"), "editorWarning.foreground": color("waiting"),
        "editorMarkerNavigationError.background": color("error"), "editorMarkerNavigationWarning.background": color("waiting"),
        "editorMarkerNavigation.background": color("popup"),
        "peekView.border": color("accent"), "peekViewTitle.background": color("popup"), "peekViewResult.background": color("popup"),
        "peekViewEditor.background": color("background"), "peekViewEditorGutter.background": color("background"),
        ...Object.fromEntries(["list.activeSelection", "list.inactiveSelection", "editorSuggestWidget.selected"].flatMap(name =>
            [[name + "Background", color("accentBackground")], [name + "Foreground", color("textStrong")]])),
        "list.hoverBackground": color("raised"), "list.focusOutline": color("accent"),
        "list.highlightForeground": color("accent"), "editorHoverWidget.highlightForeground": color("accent"),
        "editorSuggestWidget.highlightForeground": color("accent"), "editorSuggestWidget.focusHighlightForeground": color("accent"),
    } });
}

function restyle() {
    applyColors();
    const { font, size } = look();
    for (const shown of [editor, comparison?.editor]) shown?.updateOptions({ fontFamily: font, fontSize: size });
}

// 普通的编辑器和对比时相同的
function options() {
    const { font, size } = look();
    return {
        theme: "cerdr", fontFamily: font, fontSize: size,
        automaticLayout: true, fixedOverflowWidgets: true, scrollBeyondLastLine: false, minimap: { enabled: false },
        readOnlyMessage: { value: qsTr("这个文件不能写入") },
        unicodeHighlight: { ambiguousCharacters: false },  // 中文的标点不是可疑字符
        unusualLineTerminators: "off",  // 不改动，也不询问
        dropIntoEditor: { enabled: false },
        autoClosingOvertype: "always",  // 补全加上的“)”也能直接输入“)”越过，否则会多出一个
    };
}

function start() {
    // 要在使用 Monaco 的其它部分之前，否则换掉的两种服务不起作用，见 jump.js
    editor = monaco.editor.create(document.getElementById("editor"), { ...options(), model: null }, { textModelService: otherFiles, labelService: shortNames });
    applyColors();
    monaco.editor.setTheme("cerdr");

    // 语法检查由语言支持提供，见 language.js。这里自带的不认识项目的设置，会报告并不存在的错误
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

    // 对比时也有效，因此不只登记在一个编辑器上
    const { KeyMod: mod, KeyCode: key } = monaco;
    const keys = { KeyS: () => host.saveCurrent(), KeyW: () => host.closeFile(), KeyP: () => host.find(),
                   PageDown: () => host.step(1), PageUp: () => host.step(-1) };
    for (const [name, run] of Object.entries(keys)) {
        monaco.editor.registerCommand("cerdr." + name, run);
        monaco.editor.addKeybindingRule({ keybinding: mod.CtrlCmd | key[name], command: "cerdr." + name });
    }
    document.addEventListener("keydown", e => {  // 预览时 Monaco 收不到
        if (!reading || e.shiftKey) return;
        if (e.altKey && (e.code === "ArrowLeft" || e.code === "ArrowRight")) {
            e.preventDefault();
            return page.travel(e.code === "ArrowLeft" ? -1 : 1);
        }
        if (e.altKey) return;
        if (e.code === "KeyE" && !e.ctrlKey && !e.metaKey) {
            e.preventDefault();  // 不写进编辑器
            return host.edit();
        }
        if (!(e.ctrlKey || e.metaKey) || !keys[e.code]) return;
        e.preventDefault();
        keys[e.code]();
    });
    startJumps();
    document.addEventListener("paste", pasteImage, true);  // 在 Monaco 之前
    editor.onDidChangeCursorPosition(reportPlace);
    editor.onDidScrollChange(reportPlace);
    document.getElementById("reader").addEventListener("scroll", reportPlace);
    window.addEventListener("cerdrstyle", restyle);
    // 面板得到焦点时，由编辑器接收输入
    window.addEventListener("focus", () => (reading ? preview.place : shownEditor()).focus());
    if (document.hasFocus()) editor.focus();
}

new QWebChannel(qt.webChannelTransport, channel => {
    ({ host, cerdr } = channel.objects);
    window.addEventListener("error", e => cerdr.failed(e.message));
    require.config({ paths: { vs: new URL("monaco/vs", location.href).href } });
    require(["vs/editor/editor.main"], () => {
        start();
        cerdr.ready();
    }, e => cerdr.failed(String(e?.message ?? e)));
});
