// 颜色和字体。mod 使用这里的名称，不写死颜色，这样换主题时全部界面一起变化。
#pragma once
#include <QColor>
#include <QObject>
#include <QtQml/qqmlregistration.h>
#include <algorithm>

class Theme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.theme")

#define CERDR_COLOR(name, value)                 \
private:                                         \
    Q_PROPERTY(QColor name READ name CONSTANT)   \
public:                                          \
    QColor name() const { return QColor(value); }

    CERDR_COLOR(background, "#1e1e1e")
    CERDR_COLOR(sidebar, "#252526")
    CERDR_COLOR(input, "#2b2b2c")
    CERDR_COLOR(raised, "#333334")
    CERDR_COLOR(hover, "#2d2e30")
    CERDR_COLOR(selected, "#3a3d41")
    CERDR_COLOR(border, "#3a3a3a")
    CERDR_COLOR(accent, "#4a90c2")
    CERDR_COLOR(accentBackground, "#37506a")  // 选中的选项
    CERDR_COLOR(text, "#d4d4d4")
    CERDR_COLOR(textStrong, "#ffffff")
    CERDR_COLOR(textDim, "#909090")
    CERDR_COLOR(textNote, "#c8b48a")  // 等待的原因等补充说明
    CERDR_COLOR(working, "#5b9dd9")
    CERDR_COLOR(waiting, "#e5a03c")
    CERDR_COLOR(done, "#6cbf6c")
    CERDR_COLOR(error, "#e06060")
    CERDR_COLOR(noticeBackground, "#35404a")
    CERDR_COLOR(warningBackground, "#6a4a20")
    CERDR_COLOR(addedBackground, "#1d3526")  // 代码改动中增加和删除的行
    CERDR_COLOR(removedBackground, "#43262a")
    CERDR_COLOR(scrollbar, "#80a0a0a0")
#undef CERDR_COLOR

    Q_PROPERTY(int fontSize READ fontSize CONSTANT)  // 像素
    Q_PROPERTY(int smallFontSize READ smallFontSize CONSTANT)
    Q_PROPERTY(QString terminalFont READ terminalFont WRITE setTerminalFont NOTIFY terminalFontChanged)
    Q_PROPERTY(qreal terminalFontSize READ terminalFontSize WRITE setTerminalFontSize NOTIFY
                   terminalFontChanged)  // 点
public:
    using QObject::QObject;
    int fontSize() const { return 14; }
    int smallFontSize() const { return 12; }
    QString terminalFont() const { return terminalFont_; }
    void setTerminalFont(const QString& f) {
        if (f.isEmpty() || f == terminalFont_) return;
        terminalFont_ = f;
        emit terminalFontChanged();
    }
    qreal terminalFontSize() const { return terminalFontSize_; }
    void setTerminalFontSize(qreal s) {
        s = std::clamp(s, 5.0, 72.0);
        if (qFuzzyCompare(s, terminalFontSize_)) return;
        terminalFontSize_ = s;
        emit terminalFontChanged();
    }

signals:
    void terminalFontChanged();

private:
    // 不用 QFontDatabase::systemFont(FixedFont)：有的系统会返回并非等宽的字体
    QString terminalFont_ = QStringLiteral("monospace");
    qreal terminalFontSize_ = 11;
};
