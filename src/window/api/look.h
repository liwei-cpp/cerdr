// 样式为一个部件写明的样子，见 docs/mod-design.md 第 5 节“部件样式”。没有写的是 undefined，
// 由使用它的一方决定。mod 通常使用 Part 和 PartText，它们已经照着画。
#pragma once
#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class CerdrApi;
class QQuickItem;

class Look : public QObject, public QQmlParserStatus {
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    QML_ELEMENT
    Q_PROPERTY(QString part READ part WRITE setPart NOTIFY partChanged)  // mod.json 的 parts 中的名称，或者公用控件的
    Q_PROPERTY(bool hovered READ hovered WRITE setHovered NOTIFY stateChanged)
    Q_PROPERTY(bool selected READ selected WRITE setSelected NOTIFY stateChanged)
    // 选中时 mod 原来靠什么表示：fill、border，或者为空。样式没有写选中的样子时，这一项保持原来的，否则看不出来
    Q_PROPERTY(QString mark READ mark WRITE setMark NOTIFY stateChanged)
    // 供 PartText 使用，没有写时是平常的样子
    Q_PROPERTY(QString family READ family NOTIFY changed)
    Q_PROPERTY(int boldness READ boldness NOTIFY changed)
    Q_PROPERTY(qreal gaps READ gaps NOTIFY changed)
    Q_PROPERTY(int larger READ larger NOTIFY changed)  // 比平常大多少像素

// 名称和含义见 src/server/style_files.cpp 的 partFields，测试会检查两边是否一致
#define CERDR_LOOK(name)                               \
private:                                               \
    Q_PROPERTY(QVariant name READ name NOTIFY changed) \
public:                                                \
    QVariant name() const { return value(QStringLiteral(#name)); }

    CERDR_LOOK(fill)
    CERDR_LOOK(fillTo)
    CERDR_LOOK(across)
    CERDR_LOOK(border)
    CERDR_LOOK(borderWidth)
    CERDR_LOOK(sides)
    CERDR_LOOK(radius)
    CERDR_LOOK(image)
    CERDR_LOOK(edges)
    CERDR_LOOK(tile)
    CERDR_LOOK(shadow)
    CERDR_LOOK(shadowSize)
    CERDR_LOOK(shadowOffset)
    CERDR_LOOK(height)
    CERDR_LOOK(padding)
    CERDR_LOOK(spacing)
    CERDR_LOOK(text)
    CERDR_LOOK(detail)
    CERDR_LOOK(font)
    CERDR_LOOK(fontSize)
    CERDR_LOOK(weight)
    CERDR_LOOK(letterSpacing)
#undef CERDR_LOOK

public:
    using QObject::QObject;
    QString part() const { return part_; }
    void setPart(const QString& part);
    bool hovered() const { return hovered_; }
    void setHovered(bool on) { setState(hovered_, on); }
    bool selected() const { return selected_; }
    void setSelected(bool on) { setState(selected_, on); }
    QString mark() const { return mark_; }
    void setMark(const QString& mark);
    QString family() const;
    int boldness() const;
    qreal gaps() const { return written_.isEmpty() ? 0 : value("letterSpacing").toReal(); }
    int larger() const;

    // mod 的界面都建立在这样标记过的 QQmlContext 中，由此知道一个控件用在哪个 mod 里
    static constexpr const char* kMod = "cerdrMod";

signals:
    void partChanged();
    void stateChanged();
    void changed();

protected:
    void classBegin() override {}
    void componentComplete() override;
    virtual void refresh() {}  // 写明的样子、状态或者主题有变化
    QVariant value(const QString& name) const;

    QPointer<CerdrApi> api_;
    QVariantMap written_;  // 样式中写明的，hover 和 selected 是其中的 QVariantMap

private:
    void setState(bool& state, bool on);
    void stateSet();
    void read();

    QString part_, mod_, mark_ = "fill";
    bool hovered_ = false, selected_ = false, complete_ = false;
};

// 供 Part 使用：由 mod 原来的样子和样式写明的，得出实际的样子。写在 C++ 中，因为界面里的每一项都要算
class PartLook : public Look {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QColor ownFill READ ownFill WRITE setOwnFill NOTIFY ownChanged)
    Q_PROPERTY(QColor ownLine READ ownLine WRITE setOwnLine NOTIFY ownChanged)  // 没有写时是主题的 border
    Q_PROPERTY(qreal ownLineWidth READ ownLineWidth WRITE setOwnLineWidth NOTIFY ownChanged)
    Q_PROPERTY(qreal ownCorner READ ownCorner WRITE setOwnCorner NOTIFY ownChanged)
    Q_PROPERTY(QColor shownFill READ shownFill NOTIFY fillShown)
    Q_PROPERTY(QColor shownLine READ shownLine NOTIFY lineShown)
    Q_PROPERTY(qreal shownLineWidth READ shownLineWidth NOTIFY lineShown)
    Q_PROPERTY(qreal shownCorner READ shownCorner NOTIFY cornerShown)
    // 由 Part 自己画的。有渐变、图片、阴影，或者只画几边的边框时，由 PartLayers 画
    Q_PROPERTY(QColor plainFill READ plainFill NOTIFY fillShown)
    Q_PROPERTY(qreal plainLineWidth READ plainLineWidth NOTIFY lineShown)
public:
    using Look::Look;
    QColor ownFill() const { return ownFill_; }
    void setOwnFill(const QColor& c) { setOwn(ownFill_, c); }
    QColor ownLine() const { return ownLine_; }
    void setOwnLine(const QColor& c) { setOwn(ownLine_, c); }
    qreal ownLineWidth() const { return ownLineWidth_; }
    void setOwnLineWidth(qreal w) { setOwn(ownLineWidth_, w); }
    qreal ownCorner() const { return ownCorner_; }
    void setOwnCorner(qreal r) { setOwn(ownCorner_, r); }
    QColor shownFill() const { return fill_; }
    QColor shownLine() const { return line_; }
    qreal shownLineWidth() const { return lineWidth_; }
    qreal shownCorner() const { return corner_; }
    QColor plainFill() const { return layers_ ? QColor(Qt::transparent) : fill_; }
    qreal plainLineWidth() const { return layers_ ? 0 : lineWidth_; }

signals:
    void ownChanged();
    void fillShown();
    void lineShown();
    void cornerShown();

protected:
    void refresh() override;

private:
    template <class T>
    void setOwn(T& own, const T& now) {
        if (own == now) return;
        own = now;
        emit ownChanged();
        refresh();
    }
    bool layered() const;

    QColor ownFill_ = Qt::transparent, ownLine_, fill_ = Qt::transparent, line_ = Qt::transparent;
    qreal ownLineWidth_ = 0, ownCorner_ = 0, lineWidth_ = 0, corner_ = 0;
    QPointer<QQuickItem> layers_;
};
