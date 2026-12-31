// 在网页中显示 Markdown，编辑器的预览使用，不依赖 Monaco。需要先载入 lib 中的 markdown-it、DOMPurify 和
// highlight.js（由 scripts/setup.sh 下载）；有流程图时才载入 mermaid。样子见 markdown.css。
//
// 文档可能是别人写的：其中的 HTML 先经过 DOMPurify，不能运行脚本；网上的图片换成链接。
"use strict";

class MarkdownView {
    static available() { return Boolean(window.markdownit && window.DOMPurify && window.hljs); }

    // 在 place 中显示，它自己滚动。用户点击链接时调用 open({ url }) 或 open({ path, line })，按 Ctrl+F 时调用 find()
    constructor(place, open, find) {
        this.place = place;
        this.open = open;
        this.body = place.appendChild(document.createElement("article"));
        this.body.className = "markdown";
        this.diagrams = new Map();  // 源文字 → 画好的，内容变化时不必重画没有变的
        this.parser = createParser();
        this.cleaner = createCleaner();
        const follow = e => {
            const link = e.target.closest?.("a[href]");
            if (!link || !this.body.contains(link)) return;
            e.preventDefault();
            if (e.button === 0) this.follow(link.getAttribute("href"));
        };
        place.addEventListener("click", follow);
        place.addEventListener("auxclick", follow);
        place.addEventListener("keydown", e => {
            if (e.code !== "KeyF" || !(e.ctrlKey || e.metaKey) || e.shiftKey || e.altKey) return;
            e.preventDefault();
            find();
        });
        window.addEventListener("cerdrstyle", () => this.redraw());
    }

    // folder 是文档所在的目录，base 是它的网址，用来找其中的图片。只换掉不同的几处，因此没有变的图片和流程图不会闪
    show(text, folder, base) {
        this.folder = folder;
        this.base = base;
        this.lines = text.split("\n").length;
        const clean = this.cleaner.sanitize(this.parser.render(withFrontMatter(text)), kAllowed);
        const spare = new Map();
        for (const old of this.body.children) spare.set(old.source, [...(spare.get(old.source) ?? []), old]);
        const next = [...clean.children].map(node => {
            const source = sourceOf(node), old = spare.get(source)?.shift();
            if (!old) {
                node.source = source;
                this.finish(node);
                return node;
            }
            // 上面增加或减少了几行时，内容相同，行号不同
            const lines = [node, ...node.querySelectorAll("[data-line]")].map(n => n.dataset.line);
            [old, ...old.querySelectorAll("[data-line]")].forEach((n, i) => { if (lines[i]) n.dataset.line = lines[i]; });
            return old;
        });
        next.forEach((node, i) => {
            if (this.body.children[i] !== node) this.body.insertBefore(node, this.body.children[i] ?? null);
        });
        while (this.body.children.length > next.length) this.body.lastElementChild.remove();
        nameHeadings(this.body);
        this.draw();
    }

    // ---- 位置 ----
    // 最上面显示的是源文件的第几行，可以是小数。没有滚动过时是 0
    topLine() {
        const y = this.place.scrollTop;
        if (y <= 0) return 0;
        const [a, b] = around(this.marks(), m => m.top <= y);
        return a.line + (b.top > a.top ? (y - a.top) / (b.top - a.top) * (b.line - a.line) : 0);
    }
    // 使这一行在最上面，或者往下 margin 像素处
    scrollTo(line, margin = 0) {
        const [a, b] = around(this.marks(), m => m.line <= line);
        const part = b.line > a.line ? Math.min(1, (line - a.line) / (b.line - a.line)) : 0;
        this.place.scrollTop = line <= 0 ? 0 : a.top + part * (b.top - a.top) - margin;
    }
    // 源文件的哪一行显示在哪里，从上到下
    marks() {
        const from = this.place.getBoundingClientRect().top - this.place.scrollTop, all = [{ line: 1, top: 0 }];
        for (const node of this.body.querySelectorAll("[data-line]")) {
            const line = Number(node.dataset.line), top = node.getBoundingClientRect().top - from, last = all[all.length - 1];
            if (line > last.line && top >= last.top) all.push({ line, top });
        }
        all.push({ line: Math.max(this.lines + 1, all[all.length - 1].line), top: this.place.scrollHeight });
        return all;
    }

    // ---- 链接 ----
    follow(href) {
        if (href.startsWith("#")) return this.jump(decode(href.slice(1)));
        if (/^(https?|mailto):/i.test(href)) return this.open({ url: href });
        if (/^[a-z][a-z0-9+.-]*:/i.test(href) && !/^file:/i.test(href)) return;
        const [file, place = ""] = href.replace(/^file:\/\//i, "").split("#");
        this.open({ path: absolute(this.folder, decode(file.split("?")[0])), line: Number(/^L(\d+)/.exec(place)?.[1] ?? 0) });
    }
    jump(name) {
        const all = [...this.body.querySelectorAll("[data-anchor]")];
        const to = all.find(n => n.dataset.anchor === name) ?? all.find(n => n.dataset.anchor === name.toLowerCase());
        if (to) this.place.scrollTop += to.getBoundingClientRect().top - this.place.getBoundingClientRect().top - 8;
    }

    // ---- 图片、代码和流程图 ----
    finish(node) {
        const all = what => [...(node.matches(what) ? [node] : []), ...node.querySelectorAll(what)];
        for (const image of all("img")) this.placeImage(image);
        for (const code of all("code[data-language]")) {
            const language = code.dataset.language.toLowerCase();
            if (language === "mermaid") code.parentElement.classList.add("diagram");
            else if (hljs.getLanguage(language) && code.textContent.length < 100000)
                code.innerHTML = hljs.highlight(code.textContent, { language, ignoreIllegals: true }).value;
        }
    }
    placeImage(image) {
        const src = image.getAttribute("src") ?? "", label = image.getAttribute("alt") || src.split("/").pop();
        const instead = (text, href) => {
            const to = document.createElement(href && !image.closest("a") ? "a" : "span");
            if (to.tagName === "A") to.href = href;
            to.className = "noImage";
            to.textContent = text;
            image.replaceWith(to);
        };
        if (/^(https?:)?\/\//i.test(src)) return instead("图片：" + label, src.startsWith("//") ? "https:" + src : src);
        if (/^data:/i.test(src)) return;
        image.addEventListener("error", () => instead(qsTr("找不到图片：%1").replace("%1", () => decode(src))));
        try { image.src = new URL(src, this.base).href; } catch { instead(qsTr("找不到图片：%1").replace("%1", () => src)); }
    }
    // 流程图画在 <pre> 里面，画好以后隐藏原文；写错时留着原文，下面是错误。一个一个地画，期间内容又变了时不再画旧的
    async draw() {
        const turn = this.turn = (this.turn ?? 0) + 1, places = [...this.body.querySelectorAll("pre.diagram")];
        const used = new Set(places.map(p => p.firstChild.textContent));
        for (const text of this.diagrams.keys()) if (!used.has(text)) this.diagrams.delete(text);
        for (const place of places) {
            const code = place.firstChild, text = code.textContent;
            if (place.childElementCount > 1) continue;
            const made = this.diagrams.get(text) ?? await drawDiagram(text);
            if (turn !== this.turn) return;
            this.diagrams.set(text, made);
            const shown = place.appendChild(document.createElement("div"));
            shown.className = made.error ? "diagramError" : "diagramPicture";
            if (made.error) shown.textContent = made.error;
            else {
                shown.innerHTML = made.svg;
                // 面板窄时缩小，但是字还要看得清，再窄就左右滚动
                const { width } = shown.firstChild.viewBox.baseVal;
                shown.firstChild.style.minWidth = 0.75 * width + "px";
            }
            code.hidden = !made.error;
        }
    }
    redraw() {  // 换了主题。颜色画在流程图里面，因此要重画
        this.diagrams.clear();
        for (const shown of this.body.querySelectorAll("pre.diagram > div")) {
            shown.previousSibling.hidden = false;
            shown.remove();
        }
        this.draw();
    }
}

// ---- 从 Markdown 到 HTML ----

const kAllowed = {
    USE_PROFILES: { html: true }, RETURN_DOM_FRAGMENT: true, ALLOW_DATA_ATTR: true,
    FORBID_TAGS: ["style", "form", "input", "button", "select", "textarea", "source", "audio", "video"],
    FORBID_ATTR: ["style", "class", "srcset"],
};

function createParser() {
    const md = window.markdownit({ html: true, linkify: true });
    md.linkify.set({ fuzzyLink: false, fuzzyEmail: false });  // README.md 不是网址，虽然 .md 是一个域名
    const { escapeHtml } = md.utils, rules = md.renderer.rules;
    const code = (text, language, line) => `<pre data-line="${line}"><code data-language="${escapeHtml(language)}">${escapeHtml(text)}</code></pre>\n`;
    rules.fence = (all, i) => code(all[i].content, all[i].info.trim().split(/\s+/)[0], all[i].map[0] + 1);
    rules.code_block = (all, i) => code(all[i].content, "", all[i].map[0] + 1);
    md.core.ruler.push("cerdr", state => state.tokens.forEach((token, i) => {
        if (token.map && token.nesting === 1) token.attrSet("data-line", String(token.map[0] + 1));
        const side = /text-align:(\w+)/.exec(token.attrGet("style") ?? "");  // 表格各列的对齐
        if (side) token.attrSet("align", side[1]);
        // 任务列表：列表项的第一段以 [ ] 或者 [x] 开头
        const first = token.type === "list_item_open" && state.tokens[i + 2]?.type === "inline" ? state.tokens[i + 2].children[0] : null;
        const task = first?.type === "text" ? /^\[([ xX])\]\s+/.exec(first.content) : null;
        if (!task) return;
        first.content = first.content.slice(task[0].length);
        token.attrSet("data-task", task[1] === " " ? "todo" : "done");
    }));
    return md;
}

// 开头的属性（两行 --- 之间）显示成代码，行号不变
function withFrontMatter(text) {
    return text.replace(/^---[ \t]*(\r?\n[^]*?\r?\n)---[ \t]*(?=\r?\n|$)/, (all, inside) => inside.includes("```") ? all : "```yaml" + inside + "```");
}

// id 可能与网页自己的相同，因此改成 data-anchor，只用来跳转
function createCleaner() {
    const cleaner = window.DOMPurify(window);
    cleaner.addHook("uponSanitizeAttribute", (node, data) => {
        if (data.attrName !== "id" && data.attrName !== "name") return;
        node.setAttribute("data-anchor", data.attrValue);
        data.keepAttr = false;
    });
    return cleaner;
}

// 与 GitHub 相同的写法，例如 “## 1. 开始 使用” 是 #1-开始-使用
function nameHeadings(body) {
    const times = Object.create(null);
    for (const heading of body.querySelectorAll("h1, h2, h3, h4, h5, h6")) {
        const name = heading.textContent.trim().toLowerCase().replace(/[^\p{L}\p{M}\p{N}\p{Pc}\- ]/gu, "").replaceAll(" ", "-");
        times[name] = (times[name] ?? -1) + 1;
        heading.dataset.anchor = times[name] ? name + "-" + times[name] : name;
    }
}

// 与行号无关的内容，用来判断这一段有没有变
function sourceOf(node) { return node.outerHTML.replace(/ data-line="\d+"/g, ""); }

function decode(text) { try { return decodeURIComponent(text); } catch { return text; } }

function absolute(folder, path) {
    const parts = [];
    for (const part of (path.startsWith("/") ? path : folder + "/" + path).split("/")) {
        if (part === "..") parts.pop();
        else if (part && part !== ".") parts.push(part);
    }
    return "/" + parts.join("/");
}

// marks 中最后一个符合的，和它的下一个
function around(marks, fits) {
    let low = 0, high = marks.length - 1;
    while (low < high) {
        const middle = (low + high + 1) >> 1;
        if (fits(marks[middle])) low = middle; else high = middle - 1;
    }
    return [marks[low], marks[Math.min(low + 1, marks.length - 1)]];
}

// ---- 流程图 ----

const kHere = new URL(".", document.currentScript.src);
let mermaidLoaded = null, diagramCount = 0;

function loadMermaid() {
    return mermaidLoaded ??= new Promise((done, failed) => {
        const script = document.createElement("script");
        script.src = new URL("lib/mermaid.min.js", kHere).href;
        script.onload = done;
        script.onerror = () => failed(new Error(qsTr("不能载入画流程图的库")));
        document.head.append(script);
    });
}

async function drawDiagram(text) {
    try {
        await loadMermaid();
        const style = getComputedStyle(document.documentElement), color = name => style.getPropertyValue("--" + name).trim().slice(0, 7);
        mermaid.initialize({
            startOnLoad: false, securityLevel: "strict", suppressErrorRendering: true, theme: "base",
            fontFamily: style.getPropertyValue("--font"),
            themeVariables: {
                darkMode: style.getPropertyValue("--dark").trim() === "1", fontSize: style.getPropertyValue("--fontSize"),
                background: color("background"), textColor: color("text"), lineColor: color("textDim"), titleColor: color("textStrong"),
                primaryColor: color("raised"), primaryTextColor: color("text"), primaryBorderColor: color("accent"),
                secondaryColor: color("selected"), tertiaryColor: color("sidebar"), tertiaryBorderColor: color("border"),
                noteBkgColor: color("noticeBackground"), noteTextColor: color("text"), noteBorderColor: color("border"),
                edgeLabelBackground: color("background"),
            },
        });
        return { svg: (await mermaid.render("diagram-" + ++diagramCount, text)).svg };
    } catch (e) {
        return { error: qsTr("流程图有错误：%1").replace("%1", () => e?.message ?? e) };
    }
}
