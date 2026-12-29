// 颜色和字体，由后台按主题算好。mod 使用这里的名称，不写死颜色，这样换主题时全部界面一起变化。
#pragma once
#include <QColor>
#include <QHash>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class Theme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.theme")

// 后面的颜色用在第一次打开窗口、还没有连接到后台时，与自带的主题 dark 相同
#define CERDR_COLOR(name, standard)                    \
private:                                               \
    Q_PROPERTY(QColor name READ name NOTIFY changed)   \
public:                                                \
    QColor name() const { return colors_.value(QStringLiteral(#name), QColor(standard)); }

    CERDR_COLOR(background, "#1e1e1e")
    CERDR_COLOR(canvas, "#141414")  // 面板后面的底色，在面板之间的间距中能看见
    CERDR_COLOR(sidebar, "#252526")
    CERDR_COLOR(popup, "#252526")   // 菜单、对话框等盖在别的内容上面的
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
    CERDR_COLOR(icon, "#c8c8c8")
    CERDR_COLOR(working, "#5b9dd9")
    CERDR_COLOR(waiting, "#e5a03c")
    CERDR_COLOR(done, "#6cbf6c")
    CERDR_COLOR(error, "#e06060")
    CERDR_COLOR(noticeBackground, "#35404a")
    CERDR_COLOR(warningBackground, "#6a4a20")
    CERDR_COLOR(addedBackground, "#1d3526")  // 代码改动中增加和删除的行
    CERDR_COLOR(removedBackground, "#43262a")
    CERDR_COLOR(scrollbar, "#80a0a0a0")
    CERDR_COLOR(terminalBackground, "#1e1e1e")
    CERDR_COLOR(terminalText, "#d4d4d4")
    CERDR_COLOR(terminalSelection, "#3a5a8c")
#undef CERDR_COLOR

    Q_PROPERTY(bool dark READ dark NOTIFY changed)         // 背景是深色的
    Q_PROPERTY(int fontSize READ fontSize NOTIFY changed)  // 像素
    Q_PROPERTY(int smallFontSize READ smallFontSize NOTIFY changed)
    Q_PROPERTY(int gap READ gap NOTIFY changed)        // 面板之间的距离，为 0 时是一条线
    Q_PROPERTY(int radius READ radius NOTIFY changed)  // 面板的圆角
    Q_PROPERTY(QString terminalFont READ terminalFont NOTIFY terminalFontChanged)
    Q_PROPERTY(qreal terminalFontSize READ terminalFontSize WRITE setTerminalFontSize NOTIFY
                   terminalFontChanged)  // 点
public:
    using QObject::QObject;
    bool dark() const { return given_.value("dark", true).toBool(); }
    int fontSize() const { return given_.value("fontSize", 14).toInt(); }
    int smallFontSize() const { return fontSize() - 2; }
    int gap() const { return given_.value("gap", 0).toInt(); }
    int radius() const { return given_.value("radius", 0).toInt(); }
    // 不用 QFontDatabase::systemFont(FixedFont)：有的系统会返回并非等宽的字体
    QString terminalFont() const { return given_.value("terminalFont", "monospace").toString(); }
    qreal terminalFontSize() const { return terminalFontSize_; }
    void setTerminalFontSize(qreal points);  // 只改变这个窗口的

    // 主题和样式中的写法，例如 #1e1e1e80。Qt 要求透明度写在最前面，这里与网页相同，写在最后
    static QColor parse(QString written);
    void apply(const QVariantMap& theme);  // 后台给出的全部颜色和字体
    // 把主题记在文件中，下次打开窗口时，连接到后台之前就使用它，否则浅色的主题会先闪过深色
    void remember(const QString& file);

signals:
    void changed();
    void terminalFontChanged();

private:
    QVariantMap given_;
    QHash<QString, QColor> colors_;
    QString file_;
    qreal terminalFontSize_ = 11;
};
