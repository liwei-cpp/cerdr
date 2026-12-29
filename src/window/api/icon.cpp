#include "icon.h"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QQmlContext>
#include <QQmlFile>
#include <QQuickWindow>
#include <QSGImageNode>

#include "cerdr_api.h"

Icon::Icon(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setImplicitSize(16, 16);
}

void Icon::componentComplete() {
    QQuickItem::componentComplete();
    theme_ = CerdrApi::of(this)->theme();
    connect(theme_, &Theme::changed, this, [this] {
        if (color_.isValid()) return;
        emit colorChanged();
        draw();
    });
    read();
}

void Icon::setSource(const QUrl& source) {
    if (source == source_) return;
    source_ = source;
    emit sourceChanged();
    read();
}

void Icon::setRelativeTo(QQuickItem* item) {
    if (item == relativeTo_) return;
    relativeTo_ = item;
    emit relativeToChanged();
    read();
}

void Icon::setColor(const QColor& color) {
    if (color == color_) return;
    color_ = color;
    emit colorChanged();
    draw();
}

void Icon::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) draw();
}

void Icon::itemChange(ItemChange change, const ItemChangeData& data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) draw();
}

void Icon::read() {
    if (!isComponentComplete()) return;
    data_.clear();
    const QQmlContext* context = qmlContext(relativeTo_ ? relativeTo_.data() : this);
    const QUrl url = context ? context->resolvedUrl(source_) : source_;
    if (QFile file(QQmlFile::urlToLocalFileOrQrc(url)); !source_.isEmpty() && file.open(QIODevice::ReadOnly)) data_ = file.readAll();
    draw();
}

void Icon::draw() {
    if (!isComponentComplete()) return;
    const bool before = ready();
    image_ = {};
    if (!data_.isEmpty() && width() > 0 && height() > 0) {
        QByteArray data = data_;
        data.replace("currentColor", color().name().toLatin1());
        QBuffer buffer(&data);
        QImageReader reader(&buffer);
        const qreal scale = window() ? window()->effectiveDevicePixelRatio() : 1;
        if (const QSize own = reader.size(); own.isValid()) reader.setScaledSize(own.scaled((size() * scale).toSize(), Qt::KeepAspectRatio));
        image_ = reader.read();
        image_.setDevicePixelRatio(scale);
    }
    replaced_ = true;
    update();
    if (ready() != before) emit readyChanged();
}

QSGNode* Icon::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    auto* node = static_cast<QSGImageNode*>(old);
    if (image_.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node || replaced_) {
        if (!node) {
            node = window()->createImageNode();
            node->setOwnsTexture(true);
        }
        node->setTexture(window()->createTextureFromImage(image_));
        node->setFiltering(QSGTexture::Linear);
        replaced_ = false;
    }
    const QSizeF size = image_.deviceIndependentSize();
    node->setRect(QRectF(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size));
    return node;
}
