// 与语言服务器交谈（LSP）。告诉它打开和修改了什么，把它报告的问题画成波浪线，鼠标停下时请它说明，
// 问它一个名字在哪里定义、在哪里使用。怎样跳过去见 jump.js，补全见 complete.js。
// 语言服务器什么时候启动和结束由 Languages.qml 决定，消息由它转交。没有用 Monaco 自带的客户端，
// 原因见 docs/mod-design.md 第 4 节“代码编辑器与语言支持”。
"use strict";

const clients = new Map();  // 语言服务器的编号 → Client

const uriOf = path => "file://" + path.split("/").map(encodeURIComponent).join("/");
function pathOf(uri) {
    try { return decodeURIComponent(new URL(uri).pathname); } catch { return ""; }
}
const placeOf = position => ({ line: position.lineNumber - 1, character: position.column - 1 });
const rangeOf = r => new monaco.Range(r.start.line + 1, r.start.character + 1, r.end.line + 1, r.end.character + 1);

class Client {
    constructor(server, root) {
        this.root = root;          // 项目所在的目录
        this.server = server;
        this.files = new Map();    // 路径 → { model, language, sign, quiet, listener, offers, unbuilt }
        this.waiting = new Map();  // 请求的编号 → 怎样处理应答
        this.next = 1;
        this.able = null;          // 它能做什么，还没有准备好时为 null
        const folder = root && uriOf(root);
        this.request("initialize", {
            processId: null, clientInfo: { name: "cerdr" },
            rootUri: folder || null, workspaceFolders: folder ? [{ uri: folder, name: root.split("/").pop() }] : null,
            capabilities: {
                general: { positionEncodings: ["utf-16"] },
                workspace: { configuration: true },
                textDocument: {
                    synchronization: { didSave: true },
                    publishDiagnostics: { versionSupport: true },  // 不写 relatedInformation，有关的说明就会写在问题里
                    hover: { contentFormat: ["markdown", "plaintext"] },
                    definition: { linkSupport: true },
                    ...completionAbilities,
                },
            },
        }).then(r => {
            this.able = r.capabilities ?? {};
            this.notify("initialized", {});
            for (const path of this.files.keys()) this.opened(path);
        }, () => {});
    }

    send(message) { host.tellLanguage(this.server, JSON.stringify({ jsonrpc: "2.0", ...message })); }
    notify(method, params) { this.send({ method, params }); }
    // token 是 Monaco 的，不再需要结果时取消
    request(method, params, token) {
        const id = this.next++;
        this.send({ id, method, params });
        token?.onCancellationRequested(() => { if (this.waiting.has(id)) this.notify("$/cancelRequest", { id }); });
        return new Promise((done, failed) => this.waiting.set(id, { done, failed }));
    }

    heard(message) {
        if (message.method === undefined) {
            const asked = this.waiting.get(message.id);
            this.waiting.delete(message.id);
            if (message.error) asked?.failed(new Error(message.error.message));
            else asked?.done(message.result);
        } else if (message.id !== undefined) this.asked(message);
        else if (message.method === "textDocument/publishDiagnostics") this.report(message.params);
    }
    // 它也会提问。没有答案时也要应答，否则它一直等着
    asked({ id, method, params }) {
        if (method === "workspace/configuration") return this.send({ id, result: params.items.map(() => null) });
        if (["client/registerCapability", "client/unregisterCapability", "window/workDoneProgress/create", "window/showMessageRequest"].includes(method))
            return this.send({ id, result: null });
        this.send({ id, error: { code: -32601, message: "不支持 " + method } });
    }

    add(path, model, language, sign, quiet) {
        const file = { model, language, sign, quiet, listener: null, offers: null };
        this.files.set(path, file);
        if (this.able) this.opened(path);
    }
    opened(path) {
        const file = this.files.get(path), { model } = file, uri = uriOf(path);
        this.notify("textDocument/didOpen", { textDocument: { uri, languageId: file.language, version: model.getVersionId(), text: model.getValue() } });
        file.offers ??= this.offer(path);
        const sync = this.able.textDocumentSync, parts = (sync?.change ?? sync) === 2;
        file.listener = model.onDidChangeContent(e => this.notify("textDocument/didChange", {
            textDocument: { uri, version: model.getVersionId() },
            // 各处的位置都是修改之前的，Monaco 从后往前排列，因此依次修改就是对的
            contentChanges: !parts || e.isFlush || e.isEolChange ? [{ text: model.getValue() }]
                : e.changes.map(c => ({ range: { start: placeOf({ lineNumber: c.range.startLineNumber, column: c.range.startColumn }),
                                                 end: placeOf({ lineNumber: c.range.endLineNumber, column: c.range.endColumn }) }, text: c.text })),
        }));
    }
    // 告诉 Monaco 在这个文件里能做什么。别的文件没有，因此菜单里也不出现
    offer(path) {
        const only = { pattern: path }, all = monaco.languages, able = this.able;
        return [
            able.hoverProvider && all.registerHoverProvider(only, { provideHover: (_, at, token) => this.hover(path, at, token).catch(() => null) }),
            able.definitionProvider && all.registerDefinitionProvider(only, { provideDefinition: (_, at, token) => this.places("definition", path, at, {}, token) }),
            able.referencesProvider && all.registerReferenceProvider(only, {
                provideReferences: (_, at, context, token) => this.places("references", path, at, { context: { includeDeclaration: context.includeDeclaration } }, token) }),
            ...offerCompletion(this, path),
        ].filter(Boolean);
    }
    remove(path) {
        const file = this.files.get(path);
        this.files.delete(path);
        this.clear(file);
        if (file.listener) this.notify("textDocument/didClose", { textDocument: { uri: uriOf(path) } });
    }
    clear(file) {
        file.listener?.dispose();
        file.offers?.forEach(o => o.dispose());
        monaco.editor.setModelMarkers(file.model, "cerdr", []);
    }
    // 别的文件可能变化了，例如用到的头文件。保存时它重新检查，没有变化时什么也不做。项目刚才还没有编译过时，
    // 它要等内容有变化才会再找一次，因此重新打开
    again() {
        const [path] = this.files.keys();
        if (!path || !this.able) return;
        this.saved(path);
        for (const [path, file] of this.files) {
            if (!file.unbuilt) continue;
            file.listener.dispose();
            this.notify("textDocument/didClose", { textDocument: { uri: uriOf(path) } });
            this.opened(path);
        }
    }
    saved(path) { if (this.able) this.notify("textDocument/didSave", { textDocument: { uri: uriOf(path) } }); }
    // 已经结束，不再有应答
    end() {
        for (const file of this.files.values()) this.clear(file);
        for (const { failed } of this.waiting.values()) failed(new Error("已经结束"));
    }

    // 它检查过一遍。内容又修改过时不用，它会再检查
    report({ uri, version, diagnostics }) {
        const path = pathOf(uri), file = this.files.get(path);
        if (!file || file.quiet || (version != null && version < file.model.getVersionId())) return;
        const unbuilt = file.unbuilt = Boolean(file.sign) && diagnostics.some(d => d.message.includes(file.sign));
        const { Error: error, Warning: warning, Info: info, Hint: hint } = monaco.MarkerSeverity;
        const marks = unbuilt ? [] : diagnostics.map(d => {
            const r = rangeOf(d.range);
            return { startLineNumber: r.startLineNumber, startColumn: r.startColumn, endLineNumber: r.endLineNumber, endColumn: r.endColumn,
                     message: d.message, severity: [error, warning, info, hint][(d.severity ?? 1) - 1] ?? info, tags: d.tags };
        });
        monaco.editor.setModelMarkers(file.model, "cerdr", marks);
        const count = severity => marks.filter(m => m.severity === severity).length;
        host.checked(path, count(error), count(warning), unbuilt);
    }

    // 问它一处的情况。内容刚换掉时，Monaco 问的可能还是原来的位置，那一行也许已经不在了
    async ask(what, path, position, more, token) {
        if (!this.files.get(path)?.model.validatePosition(position).equals(position)) return null;
        return this.request("textDocument/" + what, { textDocument: { uri: uriOf(path) }, position: placeOf(position), ...more }, token);
    }
    async hover(path, position, token) {
        const r = await this.ask("hover", path, position, {}, token);
        // 三种写法：文字，{ language, value } 是代码，{ kind, value } 是文字或者 Markdown。也可以是一组
        const parts = [r?.contents ?? []].flat().map(c => typeof c === "string" ? c : c.language ? "```" + c.language + "\n" + c.value + "\n```" : c.value);
        const contents = parts.filter(value => value?.trim()).map(value => ({ value }));
        return contents.length > 0 ? { contents, range: r.range && rangeOf(r.range) } : null;
    }
    // 定义或者引用在哪些地方。应答是一处或者几处；有的还说明原来的文字从哪里到哪里
    async places(what, path, position, more, token) {
        const r = await this.ask(what, path, position, more, token).catch(() => null), file = uri => monaco.Uri.file(pathOf(uri));
        return [r ?? []].flat().map(l => l.targetUri === undefined ? { uri: file(l.uri), range: rangeOf(l.range) } : {
            uri: file(l.targetUri), range: rangeOf(l.targetRange), targetSelectionRange: rangeOf(l.targetSelectionRange),
            originSelectionRange: l.originSelectionRange && rangeOf(l.originSelectionRange),
        });
    }
}

Object.assign(page, {
    // 用这个语言服务器检查一个已经打开的文件。它的报告中有 sign 这段文字时，说明项目还没有编译过。
    // quiet 表示不显示问题，只用来跳转和说明
    check(path, server, root, language, sign, quiet) {
        const file = files.get(path);
        if (!file) return;
        if (!clients.has(server)) clients.set(server, new Client(server, root));
        clients.get(server).add(path, file.model, language, sign, quiet);
    },
    heard(server, messages) {
        for (const m of messages) clients.get(server)?.heard(JSON.parse(m));
    },
    // 语言服务器已经结束
    unheard(server) {
        clients.get(server)?.end();
        clients.delete(server);
    },
    nextProblem() {
        const shown = shownEditor();
        shown.focus();
        shown.trigger("cerdr", "editor.action.marker.next");
    },
    // 用户回到了编辑器，期间可能在别处改过文件，或者编译过
    recheck() {
        for (const client of clients.values()) client.again();
    },
});

function clientOf(path) { return [...clients.values()].find(c => c.files.has(path)); }

// 文件关闭了，不再检查
function uncheck(path) { clientOf(path)?.remove(path); }
