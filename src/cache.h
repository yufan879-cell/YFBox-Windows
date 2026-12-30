#pragma once
#include <QList>
#include <QSet>
#include <QString>
#include <memory>
#include <atomic>

namespace Cache {
struct Group {
    QString name;
    QString detail;
    QString unavailable = {};
    bool suggested = true;
    int count = 0;
    qint64 bytes = 0;
};
struct Result {
    int removed = 0, skipped = 0;
    qint64 bytes = 0;
    bool stopped = false;
};
using Stop = std::shared_ptr<std::atomic_bool>;

// The application can only obtain a plan by scanning the signed-in user's
// known LocalAppData directory. There is no path-taking delete interface.
class Plan {
  public:
    static Plan scan(const Stop &stop = {});
#ifdef YFBOX_CACHE_FIXTURES
    static Plan fixture(const QString &root, const QSet<QString> &busy = {});
#endif
    const QList<Group> &groups() const { return summaries; }
    QStringList preview(int group, int limit = 200) const;
    Result clean(const QSet<int> &selected, const Stop &stop = {}) const;
    QString note() const { return warning; }

  private:
    struct Entry {
        QString relative;
        int rule = 0;
        quint64 volume = 0, fileId = 0, written = 0, created = 0, changed = 0;
        qint64 bytes = 0;
    };
    QString base, warning;
    QList<Group> summaries;
    QList<Entry> entries;
    bool complete = false;
#ifdef YFBOX_CACHE_FIXTURES
    QSet<QString> fixtureBusy;
#endif
    static Plan collect(const QString &root, const Stop &stop, const QSet<QString> &busy);
    bool examine(Entry &entry, bool erase) const;
};
} // namespace Cache
