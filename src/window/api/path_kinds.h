// 终端里提到的路径是文件还是目录，或者不存在。由后台查看，窗口不直接读取用户的文件。
#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include "server_link.h"

class PathKinds : public QObject {
    Q_OBJECT
public:
    enum Kind { Unknown, None, File, Folder };
    explicit PathKinds(ServerLink* link, QObject* parent = nullptr);

    // 现在知道的结果。还不知道，或者是几秒以前的，就去查看，与现在知道的不同时发出 changed
    Kind of(const QString& machine, const QString& path);

signals:
    void changed();

private:
    using Place = QPair<QString, QString>;  // 机器和路径
    struct Known {
        Kind kind = Unknown;
        qint64 at = 0;  // 查看的时间
    };
    void ask();

    ServerLink* link_;
    QHash<Place, Known> known_;
    QSet<Place> wanted_;
    QTimer soon_;  // 画面上的各处一起查看
    // 同时只查看一次：路径可能在没有响应的网络盘上，这样最多占用后台的一个工作线程
    bool asking_ = false;
    QElapsedTimer clock_;
};
