#include "theme.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

void Theme::setTerminalFontSize(qreal points) {
    points = std::clamp(points, 5.0, 72.0);
    if (qFuzzyCompare(points, terminalFontSize_)) return;
    terminalFontSize_ = points;
    emit terminalFontChanged();
}

QColor Theme::parse(QString written) {
    if (written.size() == 9) written = '#' + written.last(2) + written.sliced(1, 6);
    return QColor(written);
}

void Theme::apply(const QVariantMap& theme) {
    if (theme.isEmpty() || theme == given_) return;
    const QString font = terminalFont();
    const QVariant size = given_["terminalFontSize"];
    given_ = theme;
    if (QSaveFile file(file_); !file_.isEmpty() && QDir().mkpath(QFileInfo(file_).path()) && file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject::fromVariantMap(theme)).toJson());
        file.commit();
    }
    colors_.clear();
    for (auto it = theme.begin(); it != theme.end(); ++it) {
        if (const QString color = it->toString(); color.startsWith('#')) colors_.insert(it.key(), parse(color));
    }
    emit changed();
    // 主题中的字号没有变时，保留用户在窗口中缩放的
    if (theme["terminalFontSize"] != size) terminalFontSize_ = theme["terminalFontSize"].toReal();
    if (theme["terminalFontSize"] != size || terminalFont() != font) emit terminalFontChanged();
}

void Theme::remember(const QString& path) {
    if (QFile file(path); file.open(QIODevice::ReadOnly)) apply(QJsonDocument::fromJson(file.readAll()).object().toVariantMap());
    file_ = path;
}
