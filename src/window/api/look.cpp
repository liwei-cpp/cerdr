#include "look.h"

#include <QColor>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>

#include "cerdr_api.h"

namespace {

// 半透明的 over 盖在 below 上面的颜色
QColor over(const QColor& below, const QColor& over) {
    const float a = over.alphaF(), all = a + below.alphaF() * (1 - a);
    if (all <= 0) return below;
    const auto mix = [&](float x, float y) { return (x * a + y * below.alphaF() * (1 - a)) / all; };
    return QColor::fromRgbF(mix(over.redF(), below.redF()), mix(over.greenF(), below.greenF()), mix(over.blueF(), below.blueF()), all);
}

// PartLayers.qml。每个部件都重新读取会很慢，因此留着，随 engine 一起删除
QQmlComponent* layersFile(QQmlEngine* engine) {
    static QPointer<QQmlComponent> file;
    if (!file || file->engine() != engine) file = new QQmlComponent(engine, "Cerdr", "PartLayers", engine);
    return file;
}

}  // namespace

void Look::componentComplete() {
    complete_ = true;
    for (QQmlContext* c = qmlContext(this); c && mod_.isEmpty(); c = c->parentContext()) mod_ = c->property(kMod).toString();
    api_ = CerdrApi::of(this);
    if (api_) connect(api_->catalog(), &Catalog::changed, this, &Look::read);
    read();
}

void Look::setPart(const QString& part) {
    if (part == part_) return;
    part_ = part;
    emit partChanged();
    if (complete_) read();
}

void Look::setState(bool& state, bool on) {
    if (state == on) return;
    state = on;
    stateSet();
}

void Look::setMark(const QString& mark) {
    if (mark == mark_) return;
    mark_ = mark;
    stateSet();
}

void Look::stateSet() {
    emit stateChanged();
    if (written_.isEmpty()) return;
    refresh();
    emit changed();
}

void Look::read() {
    const QVariantMap now = api_ ? api_->catalog()->part(mod_, part_) : QVariantMap();
    const bool plain = now.isEmpty() && written_.isEmpty();
    written_ = now;
    refresh();  // 即使没有写明，主题的颜色也可能变了
    if (!plain) emit changed();
}

QString Look::family() const {
    const QVariant font = written_.isEmpty() ? QVariant() : value("font");
    return font.isValid() ? font.toString() : QGuiApplication::font().family();
}

int Look::boldness() const {
    const QVariant weight = written_.isEmpty() ? QVariant() : value("weight");
    return weight.isValid() ? weight.toInt() : int(QFont::Normal);
}

int Look::larger() const {
    const QVariant size = written_.isEmpty() ? QVariant() : value("fontSize");
    return size.isValid() ? size.toInt() - api_->theme()->fontSize() : 0;
}

QVariant Look::value(const QString& name) const {
    if (written_.isEmpty()) return {};
    const QVariant normal = written_.value(name);
    if (!hovered_ && !selected_) return normal;
    const QVariantMap state = written_[selected_ ? "selected" : "hover"].toMap();
    if (state.contains(name)) return state[name];
    if (name == "fillTo" && state.contains("fill")) return {};  // 写了底色就不再是渐变
    if (selected_) {
        const bool mark = mark_ == "fill"     ? (name == "fill" || name == "fillTo" || name == "image") && !state.contains("fill")
                          : mark_ == "border" ? (name == "border" || name == "borderWidth") && !state.contains("border")
                                              : false;
        return mark ? QVariant() : normal;
    }
    // 没有写鼠标经过的样子时，在写明的底色上变亮一点。只写了图片时，从图片透明的地方能看见
    if (name != "fill" || !(normal.isValid() || written_.contains("image"))) return normal;
    QColor light = api_->theme()->text();
    light.setAlphaF(0.1f);
    return normal.isValid() ? over(normal.value<QColor>(), light) : light;
}

bool PartLook::layered() const {
    if (written_.isEmpty()) return false;
    const auto any = [](const QVariantMap& m) { return m.contains("fillTo") || m.contains("image") || m.contains("shadow") || m.contains("sides"); };
    return any(written_) || any(written_["hover"].toMap()) || any(written_["selected"].toMap());
}

void PartLook::refresh() {
    QQmlEngine* engine = qmlEngine(this);
    if (!engine) return;  // 正在删除，例如列表收回的一项：已经脱离 engine，但仍会收到样式变化的通知
    QColor fill = ownFill_, line = ownLine_;
    qreal width = ownLineWidth_, corner = ownCorner_;
    if (!line.isValid() && api_) line = api_->theme()->border();
    if (!written_.isEmpty()) {
        if (const QVariant v = value("fill"); v.isValid()) fill = v.value<QColor>();
        else if (value("image").isValid()) fill = Qt::transparent;
        if (const QVariant v = value("border"); v.isValid()) {
            line = v.value<QColor>();
            width = std::max(width, 1.0);
        }
        if (const QVariant v = value("borderWidth"); v.isValid()) width = v.toReal();
        if (const QVariant v = value("radius"); v.isValid()) corner = v.toReal();
    }
    auto* part = qobject_cast<QQuickItem*>(parent());
    const bool had = layers_;
    if (part && layered() != had) {
        if (had) {
            layers_->deleteLater();
            layers_ = nullptr;
        } else {
            QQmlComponent* file = layersFile(engine);
            layers_ = qobject_cast<QQuickItem*>(file->createWithInitialProperties({{"look", QVariant::fromValue(this)}}, qmlContext(this)));
            if (layers_) {
                layers_->setParent(part);
                layers_->setParentItem(part);
            } else {
                qWarning().noquote() << file->errorString();
            }
        }
    }
    const bool relayered = had != bool(layers_);
    if (fill != fill_ || relayered) {
        fill_ = fill;
        emit fillShown();
    }
    if (line != line_ || width != lineWidth_ || relayered) {
        line_ = line;
        lineWidth_ = width;
        emit lineShown();
    }
    if (corner != corner_) {
        corner_ = corner;
        emit cornerShown();
    }
}
