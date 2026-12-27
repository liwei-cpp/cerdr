#include "highlighter.h"

#include <QSet>

namespace {

// 几种常见语言的关键字放在一起，不区分语言
const QSet<QString>& keywords() {
    static const QStringList all =
        QStringLiteral("auto bool break case catch char class const constexpr continue default delete do double else enum explicit extern "
                       "false final float for friend goto if inline int long namespace new noexcept nullptr operator override private "
                       "protected public return short signed sizeof static struct switch template this throw true try typedef typename "
                       "union unsigned using virtual void volatile while "
                       "and as async await def del elif except finally from global import in is lambda None nonlocal not or pass raise "
                       "self True False with yield "
                       "export extends function instanceof interface let null of package super type typeof undefined var "
                       "fn impl loop match mod move mut pub ref trait unsafe use where func go chan defer map range select "
                       "property signal readonly required alias then fi done esac local")
            .split(' ');
    static const QSet<QString> set(all.begin(), all.end());
    return set;
}

}  // namespace

Highlighter::Highlighter(QObject* parent) : QSyntaxHighlighter(parent) {
    connect(this, &Highlighter::changed, this, &QSyntaxHighlighter::rehighlight);
}

void Highlighter::setTarget(QQuickTextDocument* t) {
    if (t == target_) return;
    target_ = t;
    setDocument(t ? t->textDocument() : nullptr);
    emit changed();
}

void Highlighter::setFile(const QString& f) {
    if (f == file_) return;
    file_ = f;
    static const QStringList hash = {"py", "sh", "bash", "cmake", "yml", "yaml", "toml", "rb"};
    lineComment_ = hash.contains(f.section('.', -1)) || f.endsWith("CMakeLists.txt") ? "#" : "//";
    emit changed();
}

void Highlighter::highlightBlock(const QString& line) {
    enum { Normal = 0, InComment = 1 };  // 上一行结束时是否还在 /* */ 中
    const bool blocks = lineComment_ == "//";
    const auto isWord = [](QChar c) { return c.isLetterOrNumber() || c == '_'; };
    qsizetype i = 0;
    setCurrentBlockState(Normal);
    const auto comment = [&](qsizetype from, qsizetype search) {
        const qsizetype end = line.indexOf(QLatin1String("*/"), search);
        i = end < 0 ? line.size() : end + 2;
        if (end < 0) setCurrentBlockState(InComment);
        setFormat(int(from), int(i - from), comment_);
    };
    if (previousBlockState() == InComment) comment(0, 0);
    while (i < line.size()) {
        const QChar c = line[i];
        const qsizetype from = i;
        if (QStringView(line).sliced(i).startsWith(lineComment_)) {
            setFormat(int(i), int(line.size() - i), comment_);
            return;
        }
        if (blocks && c == '/' && i + 1 < line.size() && line[i + 1] == '*') {
            comment(i, i + 2);
        } else if (c == '"' || c == '\'' || c == '`') {
            for (++i; i < line.size() && line[i] != c; ++i)
                if (line[i] == '\\') ++i;
            i = std::min(i + 1, line.size());
            setFormat(int(from), int(i - from), string_);
        } else if (isWord(c)) {
            while (i < line.size() && isWord(line[i])) ++i;
            if (c.isDigit()) setFormat(int(from), int(i - from), number_);
            else if (keywords().contains(line.sliced(from, i - from))) setFormat(int(from), int(i - from), keyword_);
        } else {
            ++i;
        }
    }
}
