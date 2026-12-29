// 一组对象，可以直接作为 Repeater 等的模型。增减时只影响有关的项，其余界面保持不变。
#pragma once
#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

class ObjectList : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QList<QObject*> items READ items NOTIFY itemsChanged)
public:
    // role 是模型中每一项的名称，例如 terminal
    ObjectList(const char* role, QObject* parent) : QAbstractListModel(parent), role_(role) {}

    int count() const { return int(items_.size()); }
    const QList<QObject*>& items() const { return items_; }

    void append(QObject* o) {
        beginInsertRows({}, count(), count());
        items_.append(o);
        endInsertRows();
        emit itemsChanged();
        emit countChanged();
    }
    void take(QObject* o) {
        const int row = int(items_.indexOf(o));
        if (row < 0) return;
        beginRemoveRows({}, row, row);
        items_.removeAt(row);
        endRemoveRows();
        emit itemsChanged();
        emit countChanged();
    }
    // 移到前面的 to，其间的依次后移
    void moveUp(qsizetype from, qsizetype to) {
        if (from <= to || !beginMoveRows({}, int(from), int(from), {}, int(to))) return;
        items_.move(from, to);
        endMoveRows();
        emit itemsChanged();
    }

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex& index, int role) const override {
        if (role != Qt::UserRole || index.row() < 0 || index.row() >= count()) return {};
        return QVariant::fromValue(items_[index.row()]);
    }
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, role_}}; }

signals:
    void itemsChanged();
    void countChanged();

private:
    QByteArray role_;
    QList<QObject*> items_;
};
