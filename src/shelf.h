#pragma once
#include <QHash>
#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>
#include <stdexcept>
#include <functional>

class QTemporaryFile;

struct Item {
    QString id, path, batch, kind;
    qint64 bytes = 0;
    qint64 added = 0;
    bool history = false, starred = false, pinned = false, shared = false;
    bool reference() const { return kind == "reference"; }
    bool protectedItem() const { return starred || pinned; }
    bool canExpire() const { return !reference() && !protectedItem() && !shared && added > 0; }
};

// The app must hold its single-writer lock for this shelf's lifetime.
// The only removable objects are snapshots named relative to the dedicated files directory.
// An external reference is read-only and never becomes a candidate for recycling.
class Shelf {
  public:
    using Progress = std::function<void(qint64, qint64)>;
    enum class State { Available, Missing, Changed };
    explicit Shelf(QString root);
    QString root() const;
    QList<Item> items() const;
    void load();
    Item addFile(const QString &source, const QString &batch, const QString &kind = "copy",
                 const Progress &progress = {});
    Item addImage(const QImage &image, const QString &batch, bool fromDrag = false);
    QString exportFile(const QString &id, const QString &folder, const Progress &progress = {}) const;
    State state(const QString &id) const;
    void forgetAnomaly(const QString &id);
    void forgetMissing(const QString &id);
    void trash(const QString &id);
    QStringList paths(const QStringList &ids) const;
    enum Mark { History, Starred, Pinned, Shared };
    void mark(const QStringList &ids, Mark which, bool value);
    QStringList expired(qint64 nowMs, int hours) const;
    static bool validName(const QString &name);
    void reorder(const QStringList &ids);

  private:
    QString base, files, index;
    QList<Item> rows;
    QHash<QString, QString> stamps;
    bool ready = false;
    mutable QString indexIdentity;
    void validate() const;
    void checkIndex() const;
    void save(const QList<Item> &next) const;
    Item insert(QTemporaryFile &stage, const QString &name, const QString &batch, const QString &kind);
    QList<Item> select(const QStringList &ids) const;
};
