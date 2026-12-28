// 把一次请求的结果交给 mod 的回调。mod 使用的异步操作都经过这里，因此写法相同：
// done(r)，r 中是结果；r.error 为空表示成功，否则是原因，这时 r.code 是错误的种类。
#pragma once
#include <QJSValue>
#include <QJsonObject>
#include <QString>

class QObject;

// owner 是提供这个操作的对象，mod 用过它，因此知道是哪个 JS 引擎。
// 回调正常运行完时返回 true。没有回调、窗口正在关闭或者其中出错时返回 false，出错时写出文件和行号。
// warns 为假时不写：等待期间 mod 可能已经关闭，回调出错是正常的，由调用者处理
bool giveResult(const QObject* owner, const QJSValue& done, const QJsonObject& ok, const QString& error, bool warns = true);
