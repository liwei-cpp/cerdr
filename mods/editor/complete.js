// 补全和参数提示：把语言服务器给出的候选换成 Monaco 的写法。什么时候列出、怎样挑选和采用都由 Monaco 决定；
// 语言服务器没有给出候选时（例如在注释里），Monaco 列出文件里出现过的单词。
"use strict";

const completionAbilities = {
    completion: {
        contextSupport: true,
        completionItem: {
            snippetSupport: true, documentationFormat: ["markdown", "plaintext"], labelDetailsSupport: true, tagSupport: { valueSet: [1] },
            resolveSupport: { properties: ["documentation", "detail", "additionalTextEdits"] },
        },
    },
    signatureHelp: {
        contextSupport: true,
        signatureInformation: { documentationFormat: ["markdown", "plaintext"], parameterInformation: { labelOffsetSupport: true }, activeParameterSupport: true },
    },
};

// 协议中的种类从 1 开始编号，名称与 Monaco 的相同
const kindNames = ["Text", "Method", "Function", "Constructor", "Field", "Variable", "Class", "Interface", "Module", "Property", "Unit", "Value", "Enum",
    "Keyword", "Snippet", "Color", "File", "Reference", "Folder", "EnumMember", "Constant", "Struct", "Event", "Operator", "TypeParameter"];
const explained = text => typeof text === "string" ? text : text?.value ? { value: text.value } : undefined;
const editsOf = edits => edits?.map(e => ({ range: rangeOf(e.range), text: e.newText }));

function candidateOf(item, hints) {
    const edit = item.textEdit, text = edit?.newText ?? item.insertText ?? item.label, more = item.labelDetails;
    const { CompletionItemKind: kinds, CompletionItemInsertTextRule: rules } = monaco.languages;
    const one = {
        label: more ? { label: item.label, detail: more.detail, description: more.description } : item.label,
        kind: kinds[kindNames[item.kind - 1]] ?? kinds.Text, tags: item.tags,
        detail: item.detail, documentation: explained(item.documentation),
        sortText: item.sortText, filterText: item.filterText, preselect: item.preselect,
        insertText: text, additionalTextEdits: editsOf(item.additionalTextEdits),
        from: item,
    };
    if (item.insertTextFormat === 2) one.insertTextRules = rules.InsertAsSnippet;
    if (edit) one.range = edit.range ? rangeOf(edit.range) : { insert: rangeOf(edit.insert), replace: rangeOf(edit.replace) };
    // 光标停在补上的括号里时，接着提示参数
    if (hints && one.insertTextRules && text.includes("($0)")) one.command = { id: "editor.action.triggerParameterHints", title: "" };
    return one;
}

function offerCompletion(client, path) {
    const only = { pattern: path }, all = monaco.languages, { completionProvider: complete, signatureHelpProvider: hints } = client.able;
    return [
        complete && all.registerCompletionItemProvider(only, {
            triggerCharacters: complete.triggerCharacters,
            async provideCompletionItems(_, at, context, token) {
                const asked = { triggerKind: context.triggerKind + 1, triggerCharacter: context.triggerCharacter };
                const r = await client.ask("completion", path, at, { context: asked }, token).catch(() => null);
                return { suggestions: (r?.items ?? r ?? []).map(i => candidateOf(i, hints)), incomplete: r?.isIncomplete ?? false };
            },
            // 有的语言服务器在选中一项时才给出它的说明
            resolveCompletionItem: complete.resolveProvider ? async (one, token) => {
                const r = await client.request("completionItem/resolve", one.from, token).catch(() => null);
                return r ? { ...one, detail: r.detail ?? one.detail, documentation: explained(r.documentation) ?? one.documentation,
                             additionalTextEdits: editsOf(r.additionalTextEdits) ?? one.additionalTextEdits } : one;
            } : undefined,
        }),
        hints && all.registerSignatureHelpProvider(only, {
            signatureHelpTriggerCharacters: hints.triggerCharacters, signatureHelpRetriggerCharacters: hints.retriggerCharacters,
            async provideSignatureHelp(_, at, token, context) {
                const asked = { triggerKind: context.triggerKind, triggerCharacter: context.triggerCharacter, isRetrigger: context.isRetrigger };
                const r = await client.ask("signatureHelp", path, at, { context: asked }, token).catch(() => null);
                if (!r?.signatures?.length) return null;
                const signatures = r.signatures.map(s => ({
                    label: s.label, documentation: explained(s.documentation), activeParameter: s.activeParameter ?? undefined,
                    parameters: (s.parameters ?? []).map(p => ({ label: p.label, documentation: explained(p.documentation) })),
                }));
                return { value: { signatures, activeSignature: r.activeSignature ?? 0, activeParameter: r.activeParameter ?? 0 }, dispose() {} };
            },
        }),
    ];
}
