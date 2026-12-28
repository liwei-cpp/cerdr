// 面板打开的文件有没有变化。每秒向后台查看一次，只在看得见面板时进行；再次看见时立即查看。
// 由后台查看，因此文件可以在别的机器上，也可以在不支持监视的网络盘上。
#pragma once
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>

class Panel;

class FileWatch : public QObject {
    Q_OBJECT
public:
    explicit FileWatch(Panel* panel);
    const QStringList& paths() const { return paths_; }
    void setPaths(const QStringList& paths);

signals:
    // 内容、权限可能变了，或者文件不在了。开始查看时每个文件也通知一次，因为读取以后、查看之前可能已经变化
    void changed(const QString& path);

private:
    void update();
    void check();

    Panel* panel_;
    QStringList paths_;
    QHash<QString, QString> stamps_;
    QTimer timer_;
    // 同时只查看一次：文件可能在没有响应的网络盘上，这样最多占用后台的一个工作线程
    bool asking_ = false;
};
