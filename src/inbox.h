#pragma once
#include <QDateTime>
#include <QVector>
#include <QSet>
#include <QStringList>
#include <atomic>
#include <memory>

namespace Inbox {
struct Entry {
    QString path;
    qint64 size = 0, modified = 0;
    bool folder = false;
};
struct Page {
    QList<Entry> entries;
    bool limited = false;
    QString error;
};
using Stop = std::shared_ptr<std::atomic<bool>>;
bool canBrowse(const QString &folder, bool attachments = false);
bool temporary(const QString &path);
bool wechat(const QString &path, const QString &connected = {});
bool partial(const QString &path);
bool snapshotRequired(const QString &path, const QString &connected, const QString &shelf);
QString category(const QString &path);
Page scan(const QString &folder, bool chat, const Stop &cancel = {});
struct Check {
    QString stamp;
    qint64 bytes = -1;
    bool complete = false;
};
Check check(const QString &path, bool verifyContent = false);
struct Pending {
    QString path, lastStamp, issue;
    qint64 start = 0, observed = 0;
    int samples = 0;
    bool done = false;
    bool expired = false;
    bool observe(const Check &value, qint64 now);
};
} // namespace Inbox
