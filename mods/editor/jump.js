// 跳转：转到定义和列出引用时，Monaco 要显示或者打开别的文件中的一处。去哪里由语言服务器回答，见 language.js；
// 打开文件和记住走过的地方由 Main.qml 负责，因此网页释放以后仍然可以返回。
"use strict";

// 只看一眼的文件：引用的列表，按住 Ctrl 时的预览。没有打开的临时读取，用完删除。路径 → { model, users, ready, arrived }
const borrowed = new Map();
const otherFiles = {  // 代替 Monaco 的 textModelService，它自己的只认识已经打开的文件
    async createModelReference(uri) {
        const path = uri.path;
        let one = borrowed.get(path);
        const opened = one ? null : monaco.editor.getModel(uri);
        if (opened) return { object: { textEditorModel: opened }, dispose() {} };
        if (!one) {
            borrowed.set(path, one = { model: null, users: 0 });
            one.ready = new Promise(done => one.arrived = done);
            host.lend(path);
        }
        ++one.users;
        await one.ready;
        let using = true;
        return { object: { textEditorModel: one.model }, dispose() {
            if (!using) return;
            using = false;
            if (--one.users > 0 || borrowed.get(path) !== one) return;
            borrowed.delete(path);
            one.model.dispose();
        } };
    },
};

// 代替 Monaco 的 labelService：列表里写相对项目的路径，完整的太长，只看得到开头
const shortNames = {
    getUriLabel(uri) {
        const roots = [...clients.values()].map(c => c.root).filter(Boolean), root = roots.find(r => uri.path === r || uri.path.startsWith(r + "/"));
        return root === undefined ? uri.path : uri.path.slice(root.length + 1);
    },
    getUriBasenameLabel: uri => uri.path.split("/").pop(),
};

// 打开一个文件。正在看一眼的继续用同一份，因为同一个路径只能有一份
function modelFor(path, text, via) {
    const one = borrowed.get(path);
    borrowed.delete(path);
    if (one?.model) {
        if (one.model.getValue() !== text) one.model.setValue(text);
        return one.model;
    }
    const model = monaco.editor.createModel(text, languageOf(path, via), monaco.Uri.file(path));
    if (one) one.model = model, one.arrived();
    return model;
}

// 正在哪里
function placeNow() {
    const shown = shownEditor(), at = shown.getPosition();
    for (const file of files.values()) if (file.model === shown.getModel()) return { path: file.path, line: at.lineNumber, column: at.column };
    return null;
}

let arrived = null;  // 跳到的地方显示出来以后调用，Monaco 随后让那里闪一下
function arrive() {
    arrived?.(true);
    arrived = null;
}

Object.assign(page, {
    // 临时读取的内容，读不到时是原因
    lent(path, text) {
        const one = borrowed.get(path);
        if (!one) return;  // 期间打开了它
        one.model = monaco.editor.createModel(text, languageOf(path, placeNow()?.path), monaco.Uri.file(path));
        one.arrived();
    },
    travel(by) { host.travel(by, placeNow()); },
});

function startJumps() {
    monaco.editor.registerEditorOpener({
        openCodeEditor: (_, uri, to) => new Promise(done => {
            arrived = done;
            host.jump(placeNow(), uri.path, { line: to?.startLineNumber ?? to?.lineNumber ?? 1, column: to?.startColumn ?? to?.column ?? 1 });
        }),
    });
    // 引用列表旁边的预览只能看：没有打开的文件改了也不会保存
    monaco.editor.onDidCreateEditor(e => {
        if (e.getParentEditor) queueMicrotask(() => e.updateOptions({ readOnly: true, readOnlyMessage: { value: qsTr("这里只能看，双击列表中的一行就打开它") } }));
    });
    // 引用的列表中，方向键显示走到的一处，回车打开它。Monaco 自己的方向键只移动焦点，回车只是显示
    document.addEventListener("keydown", e => {
        if (!e.isTrusted || !e.target.closest?.(".ref-tree")) return;
        if (e.key === "Enter") {
            e.preventDefault();
            e.stopPropagation();
            shownEditor().trigger("list", "revealReference");
        } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
            setTimeout(() => e.target.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", code: "Enter", keyCode: 13, bubbles: true })));
        }
    }, true);
    const { KeyMod: mod, KeyCode: key } = monaco;
    for (const [name, by] of [["LeftArrow", -1], ["RightArrow", 1]]) {
        monaco.editor.registerCommand("cerdr.travel" + name, () => page.travel(by));
        monaco.editor.addKeybindingRule({ keybinding: mod.Alt | key[name], command: "cerdr.travel" + name });
    }
}
