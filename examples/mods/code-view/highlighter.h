// 给 TextEdit 中的代码着色。每次只处理变化的行，几万行的文件也不会卡住，这是用 C++ 而不用 JS 的原因。
#pragma once
#include <QColor>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QtQml/qqmlregistration.h>

class Highlighter : public QSyntaxHighlighter {
    Q_OBJECT  // 要单独写一行，否则 CMake 找不到这个类
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument* target MEMBER target_ WRITE setTarget NOTIFY changed)
    // 文件名，用来判断注释的写法
    Q_PROPERTY(QString file MEMBER file_ WRITE setFile NOTIFY changed)
    Q_PROPERTY(QColor keyword MEMBER keyword_ NOTIFY changed)
    Q_PROPERTY(QColor string MEMBER string_ NOTIFY changed)
    Q_PROPERTY(QColor number MEMBER number_ NOTIFY changed)
    Q_PROPERTY(QColor comment MEMBER comment_ NOTIFY changed)
public:
    explicit Highlighter(QObject* parent = nullptr);
    void setTarget(QQuickTextDocument* t);
    void setFile(const QString& f);

signals:
    void changed();

protected:
    void highlightBlock(const QString& line) override;

private:
    QQuickTextDocument* target_ = nullptr;
    QString file_, lineComment_ = "//";
    QColor keyword_, string_, number_, comment_;
};
