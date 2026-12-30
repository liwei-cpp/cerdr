#include "clipboard_image.h"

#include <QBuffer>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonObject>
#include <QMimeData>
#include <QRegularExpression>
#include <QUrl>

namespace {

// 文件管理器里复制的。其中有一个不是图片时为空
QStringList pictureFiles(const QMimeData& data) {
    static const QStringList known{"png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "avif"};
    QStringList files;
    if (!data.hasUrls()) return files;
    for (const QUrl& url : data.urls()) {
        if (!url.isLocalFile() || !known.contains(QFileInfo(url.toLocalFile()).suffix().toLower())) return {};
        files << url.toLocalFile();
    }
    return files;
}

}  // namespace

bool clipboardHasImage() {
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (!data) return false;
    if (!pictureFiles(*data).isEmpty()) return true;
    if (!data->hasImage()) return false;
    // 有的浏览器复制图片时，同时给出它的网址
    static const QRegularExpression address("^(https?|file|data|blob):\\S+$");
    const QString text = data->text().trimmed();
    return text.isEmpty() || address.match(text).hasMatch();
}

QJsonArray clipboardImages() {
    QJsonArray images;
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (!data) return images;
    for (const QString& file : pictureFiles(*data)) images.append(QJsonObject{{"type", QFileInfo(file).suffix().toLower()}, {"from", file}});
    if (!images.isEmpty()) return images;
    // 尽量用原来的内容，不重新压缩
    QByteArray bytes;
    QString type = "png";
    for (const auto& [mime, name] : {std::pair{"image/png", "png"}, {"image/jpeg", "jpg"}, {"image/gif", "gif"}, {"image/webp", "webp"}}) {
        if (!data->hasFormat(mime)) continue;
        bytes = data->data(mime);
        type = name;
        if (!bytes.isEmpty()) break;
    }
    if (bytes.isEmpty()) {
        QBuffer out(&bytes);
        out.open(QIODevice::WriteOnly);
        type = "png";
        if (const QImage image = qvariant_cast<QImage>(data->imageData()); !image.isNull()) image.save(&out, "PNG");
    }
    if (!bytes.isEmpty()) images.append(QJsonObject{{"type", type}, {"data", QString::fromLatin1(bytes.toBase64())}});
    return images;
}
