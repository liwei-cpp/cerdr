// 界面的文字换成译文：qsTr 和 tr 都到这里查找，规则见 docs/translation.md。只供 C++ 使用。
// 窗口自己的译文从程序的目录读取，这样没有连接到后台程序时也有；各个 mod 的由后台程序交来，见 catalog.h。
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QTranslator>

class Translator : public QTranslator {
    Q_OBJECT
public:
    // 决定用哪种语言并开始使用。在打开窗口以前调用，之后不变
    static void start();
    static Translator* current();
    // 界面可以使用的语言，每项有 id 和 name（用这种语言自己的文字写）。有译文文件的都在其中
    static QVariantList languages();

    QString language() const { return language_; }  // 编号，例如 zh
    // 各个 mod 的译文，名称 → 原文 → 译文，有相同的原文时前面的优先
    void setMods(const QList<QPair<QString, QJsonObject>>& mods);
    // 全部译文，交给网页中的脚本使用
    QJsonObject all() const;

    bool isEmpty() const override { return false; }
    // Qt 只说明是哪个文件中的文字，例如 Main，不知道是哪个 mod。mod 要用自己的译文时，把 id 写在 qsTr 的第二个参数中
    QString translate(const char* context, const char* source, const char* mod, int n) const override;

private:
    explicit Translator(QObject* parent);

    QString language_;
    QJsonObject own_;
    QHash<QString, QString> texts_;                   // 放在一起的
    QHash<QString, QHash<QString, QString>> mods_;    // 各个 mod 自己的
};
