#include "shelf.h"
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryFile>
#include <QThread>
#include <QUuid>
#include <algorithm>

#ifdef Q_OS_WIN
#include "winfiles.h"
#else
#include <sys/stat.h>
#endif

namespace {
constexpr qint64 MaxIndex = 16 * 1024 * 1024;

[[noreturn]] void fail(const QString &msg) {
    throw std::runtime_error(msg.toUtf8().constData());
}

bool redirected(const QString &path) {
#ifdef Q_OS_WIN
    if (!WinFiles::localDrive(path))
        return true;
    const auto native = WinFiles::nativePath(path);
    const DWORD attr = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT))
        return true;
#endif
    return QFileInfo(path).isSymLink();
}

void checkFolder(const QString &path) {
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(path))
        fail("暂存区不支持网络位置、离线目录或目录链接。");
#endif
    const QFileInfo f(path);
    if (!f.isDir() || redirected(path) || f.canonicalFilePath() != path)
        fail("暂存目录路径已变化或不可用，请重新检查。");
}

bool safeName(const QString &s) {
    static const QRegularExpression reserved(
        R"(^(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9¹²³]|LPT[1-9¹²³]) *(?:\.|$))",
        QRegularExpression::CaseInsensitiveOption);
    if (s.isEmpty() || s.endsWith('.') || s.endsWith(' ') || reserved.match(s).hasMatch())
        return false;
    if (s.size() > 255 ||
        s.contains(QRegularExpression(QStringLiteral("[\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}]"))))
        return false;
    for (const auto c : s)
        if (c.unicode() < 32 || QStringLiteral("/\\:*?\"<>|").contains(c))
            return false;
    return true;
}

bool validKind(const QString &kind) {
    return kind == "copy" || kind == "shot" || kind == "result" || kind == "reference" || kind == "wechat" ||
           kind == "stream" || kind == "bitmap";
}

bool validReference(const QString &path, const QString &base) {
    if (path.size() > 32000 || QDir::fromNativeSeparators(path) != path || !QDir::isAbsolutePath(path) ||
        QDir::cleanPath(path) != path || path.startsWith("//") ||
        path.startsWith(base + "/", Qt::CaseInsensitive) || path.contains(QChar::Null))
        return false;
#ifdef Q_OS_WIN
    if (path.size() < 4 || !path[0].isLetter() || path.mid(1, 2) != ":/" || path.mid(2).contains(':'))
        return false;
    for (const auto &component : path.mid(3).split('/'))
        if (!safeName(component))
            return false;
#endif
    return true;
}
void checkReference(const QString &path) {
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(QFileInfo(path).absolutePath()))
        fail("原件位置不可用，请重新选择本地文件。");
#else
    checkFolder(QFileInfo(path).absolutePath());
#endif
}

// Detect replacement, edits and hard links before handing out or retiring a copy.
// Refuse reparse points instead of following them to some other location.
QString stamp(const QString &path) {
    const QFileInfo f(path);
    if (!f.isFile() || redirected(path))
        fail("文件不可用或属于链接，请重新添加。");
#ifdef Q_OS_WIN
    WinFiles::Handle h(CreateFileW(WinFiles::wide(WinFiles::nativePath(path)), FILE_READ_ATTRIBUTES,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                   OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !WinFiles::inspect(h.get(), info) || info.nNumberOfLinks != 1 ||
        !WinFiles::matchesPath(h.get(), path))
        fail("文件身份异常，已停止操作。");
    return WinFiles::identity(info);
#else
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1)
        fail("文件身份异常，已停止操作。");
    return QStringLiteral("%1-%2-%3-%4")
        .arg(qulonglong(st.st_dev))
        .arg(qulonglong(st.st_ino))
        .arg(f.lastModified().toMSecsSinceEpoch())
        .arg(f.size());
#endif
}

#ifdef Q_OS_WIN
// Ask for the same access an atomic replacement needs without changing the
// file. Poll only a sharing violation. No disposition flags or mutations are
// issued on this handle. Never retain it over QSaveFile::commit().
bool waitForIndexReader(const QString &path, const QString &expected, const QDeadlineTimer &deadline) {
    if (expected.isEmpty())
        return false;
    const auto native = WinFiles::nativePath(path);
    while (!deadline.hasExpired()) {
        WinFiles::Handle check(CreateFileW(WinFiles::wide(native), DELETE | FILE_READ_ATTRIBUTES,
                                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (check) {
            BY_HANDLE_FILE_INFORMATION info{};
            return WinFiles::inspect(check.get(), info) && info.nNumberOfLinks == 1 &&
                   WinFiles::matchesPath(check.get(), path) && WinFiles::identity(info) == expected;
        }
        const auto reason = GetLastError();
        if (reason != ERROR_SHARING_VIOLATION && reason != ERROR_LOCK_VIOLATION)
            return false;
        QThread::msleep(3);
    }
    return false;
}
#endif

QString key(const QString &name) {
    return name.normalized(QString::NormalizationForm_C).toCaseFolded();
}

QString unused(const QString &folder, const QString &name, const QSet<QString> &reserved = {}) {
    const auto dot = name.lastIndexOf('.');
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString suffix = dot > 0 ? name.mid(dot) : QString();
    for (int i = 1; i <= 100000; ++i) {
        const auto serial = i == 1 ? QString() : QStringLiteral(" (%1)").arg(i);
        const auto room = 255 - serial.size() - suffix.size();
        if (room < 1)
            break;
        auto prefix = stem.left(room);
        if (!prefix.isEmpty() && prefix.back().isHighSurrogate())
            prefix.chop(1);
        const auto candidate = prefix + serial + suffix;
        if (!safeName(candidate))
            break;
        const auto path = QDir(folder).filePath(candidate);
        if (!reserved.contains(key(candidate)) && !QFileInfo::exists(path) && !redirected(path))
            return path;
    }
    fail("无法生成未占用的文件名，请缩短名称后重试。");
}

void snapshot(const QString &source, QTemporaryFile &stage, const Shelf::Progress &progress) {
#ifdef Q_OS_WIN
    WinFiles::copyInto(source, stage, progress);
#else
    QFile input(source);
    const auto modified = QFileInfo(source).lastModified();
    if (!input.open(QIODevice::ReadOnly) || !stage.open())
        fail("无法读取文件或创建副本。");
    const auto size = input.size();
    QByteArray block(1024 * 1024, Qt::Uninitialized);
    for (;;) {
        const auto n = input.read(block.data(), block.size());
        if (n < 0 || (n && stage.write(block.constData(), n) != n))
            fail("复制未完成，请检查空间或重试。");
        if (!n)
            break;
        if (progress)
            progress(stage.size(), size);
    }
    if (stage.size() != size || input.size() != size || modified != QFileInfo(source).lastModified())
        fail("原文件仍在变化，请等待下载完成。");
#endif
}
} // namespace

bool Shelf::validName(const QString &name) {
    return safeName(name);
}

Shelf::Shelf(QString root) {
    root = QDir::fromNativeSeparators(root);
#ifdef Q_OS_WIN
    if (!WinFiles::localDrive(root))
        fail("暂存区需要本机磁盘。");
    auto existing = root;
    while (!QFileInfo::exists(existing) && !QDir(existing).isRoot())
        existing = QFileInfo(existing).absolutePath();
    if (!WinFiles::ordinaryFolder(existing))
        fail("暂存区不能位于链接目录。");
#endif
    if (root.trimmed().isEmpty() || !QFileInfo(root).isNativePath() || !QDir::isAbsolutePath(root) ||
        QDir(root).isRoot() || redirected(root) || !QDir().mkpath(root))
        fail("无法创建独立的暂存目录。");
    base = QFileInfo(root).canonicalFilePath();
    checkFolder(base);
    files = QDir(base).filePath("files");
    index = QDir(base).filePath("index.json");
    if (redirected(files) || !QDir().mkpath(files))
        fail("无法创建副本目录。");
    checkFolder(files);
    ready = !QFileInfo::exists(index) && !redirected(index);
}

QString Shelf::root() const {
    return base;
}
QList<Item> Shelf::items() const {
    return rows;
}

void Shelf::validate() const {
    if (!ready)
        fail("请先成功加载暂存索引。");
    checkFolder(base);
    checkFolder(files);
    if (redirected(index))
        fail("索引位置异常，已停止操作。");
}

void Shelf::checkIndex() const {
    const auto current = QFileInfo::exists(index) ? stamp(index) : QString();
    if (current != indexIdentity)
        fail("暂存索引已在外部变更，已停止写入。请关闭并重新打开YF box。");
}

void Shelf::load() {
    ready = false;
    checkFolder(base);
    checkFolder(files);
    if (redirected(index))
        fail("索引位置异常，已停止操作。");
    QList<Item> next;
    indexIdentity.clear();
    QHash<QString, QString> identities;
    QSet<QString> names;
    if (QFileInfo::exists(index)) {
        indexIdentity = stamp(index);
        QFile input(index);
        if (!input.open(QIODevice::ReadOnly))
            fail("无法读取暂存索引。");
        const auto data = input.read(MaxIndex + 1);
        if (input.error() != QFileDevice::NoError || data.size() > MaxIndex)
            fail("索引过大或读取失败。");
        const auto obj = QJsonDocument::fromJson(data).object();
        if (obj.value("version").toInt() != 1 || !obj.value("items").isArray())
            fail("暂存索引格式异常，已保留原文件。");
        const auto entries = obj.value("items").toArray();
        for (const auto &entry : entries) {
            const auto o = entry.toObject();
            const auto name = o.value("name").toString();
            const auto identity = o.value("stamp").toString();
            Item item{o.value("id").toString(), QDir(files).filePath(name), o.value("batch").toString(),
                      o.value("kind").toString(), o.value("bytes").toInteger(-1)};
            item.added = o.value("added").toInteger(0);
            item.history = o.value("archived").toBool();
            item.starred = o.value("starred").toBool();
            item.pinned = o.value("pinned").toBool();
            item.shared = o.value("shared").toBool();
            if (item.reference()) {
                item.path = o.value("source").toString();
                if (!validReference(item.path, base) || QFileInfo(item.path).fileName() != name)
                    fail("原件引用异常，已停止加载。");
            } else if (o.contains("source"))
                fail("副本记录不能指向外部文件。");
            if (!safeName(name) || (!item.reference() && names.contains(key(name))) || !validKind(item.kind) ||
                QUuid(item.id).isNull() || item.id != QUuid(item.id).toString(QUuid::WithoutBraces) ||
                identities.contains(item.id) || item.bytes < 0 || item.bytes > (qint64(1) << 56) ||
                item.batch.isEmpty() || item.batch.size() > 128 || identity.size() > 256 ||
                identity.isEmpty() || o.contains("path"))
                fail("暂存记录异常，已停止加载，原文件保留。");
            if (!item.reference() && redirected(item.path))
                fail("副本路径已被链接替换，已停止加载。");
            if (!item.reference())
                names.insert(key(name));
            identities.insert(item.id, identity);
            next.append(item);
        }
    }
    checkIndex();
    rows = next;
    stamps = identities;
    ready = true;
}

void Shelf::save(const QList<Item> &next) const {
    validate();
    checkIndex();
    QJsonArray entries;
    for (const auto &item : next) {
        QJsonObject object{{"id", item.id},           {"name", QFileInfo(item.path).fileName()},
                           {"batch", item.batch},     {"kind", item.kind},
                           {"bytes", item.bytes},     {"stamp", stamps.value(item.id)},
                           {"added", item.added},     {"archived", item.history},
                           {"starred", item.starred}, {"pinned", item.pinned},
                           {"shared", item.shared}};
        if (item.reference())
            object.insert("source", item.path);
        entries.append(object);
    }
    const auto data =
        QJsonDocument(QJsonObject{{"version", 1}, {"items", entries}}).toJson(QJsonDocument::Compact);
    if (data.size() > MaxIndex)
        fail("暂存索引超过容量上限，未写入新记录。请先另存并清理不再需要的副本。");
#ifdef Q_OS_WIN
    int attempt = 0;
    QDeadlineTimer retryLimit;
#endif
    for (;;) {
        // A short-lived Windows reader without FILE_SHARE_DELETE can prevent
        // atomic replacement. Retry only a failed rename, never truncate a live
        // index and never overwrite an index changed between attempts.
        validate();
        checkIndex();
        QSaveFile out(index);
        out.setDirectWriteFallback(false);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size())
            fail("无法安全保存暂存索引，请检查磁盘空间和权限。");
#ifdef Q_OS_WIN
        if (attempt && (!out.flush() || !waitForIndexReader(index, indexIdentity, retryLimit)))
            fail("暂存索引持续被占用或已变化。原索引未覆盖，请稍后重试。");
#endif
        checkIndex();
        if (out.commit()) {
            indexIdentity = stamp(index);
            return;
        }
#ifdef Q_OS_WIN
        if (out.error() == QFileDevice::RenameError && attempt < 5) {
            if (attempt++ == 0)
                retryLimit.setRemainingTime(450, Qt::PreciseTimer);
            continue;
        }
#endif
        fail("无法替换暂存索引，可能正被占用。请检查磁盘空间和权限后重试。");
    }
}

Item Shelf::insert(QTemporaryFile &stage, const QString &name, const QString &batch, const QString &kind) {
    validate();
    if (!stage.flush())
        fail("副本未完整写入，请检查磁盘空间。");
    stage.close();
    QSet<QString> names;
    for (const auto &row : rows)
        if (!row.reference())
            names.insert(key(QFileInfo(row.path).fileName()));
    if (batch.isEmpty() || batch.size() > 128)
        fail("暂存分组无效。");
    Item item{QUuid::createUuid().toString(QUuid::WithoutBraces), unused(files, name, names), batch, kind, 0};
    item.added = QDateTime::currentMSecsSinceEpoch();
    if (!stage.rename(item.path))
        fail("无法保存副本，请缩短文件名或检查目录权限。");
    item.bytes = QFileInfo(item.path).size();
    stamps.insert(item.id, stamp(item.path));
    auto next = rows;
    next.append(item);
    try {
        save(next);
    } catch (...) {
        stamps.remove(item.id);
        throw;
    }
    stage.setAutoRemove(false);
    rows = next;
    return item;
}

Item Shelf::addFile(const QString &source, const QString &batch, const QString &kind,
                    const Progress &progress) {
    validate();
    checkIndex();
    const QFileInfo f(source);
    if (!validKind(kind) || !f.isNativePath() || !f.isAbsolute() || !safeName(f.fileName()))
        fail("仅接受普通本地文件，请先另存到本地再拖入。");
#ifdef Q_OS_WIN
    if (QStringList{"lnk", "url", "scf", "website", "library-ms", "search-ms"}.contains(f.suffix().toLower()))
        fail("不接收快捷方式或地址链接，请拖入实际文件。");
#else
    if (!f.isFile() || redirected(source))
        fail("仅接受普通本地文件。");
#endif
    if (kind == "reference") {
        const QString path = QDir::fromNativeSeparators(source);
        if (batch.isEmpty() || batch.size() > 128 || !validReference(path, base))
            fail("无法引用此位置，请添加副本。");
        checkReference(path);
        const auto identity = stamp(path);
        QFile check(path);
        if (!check.open(QIODevice::ReadOnly) || stamp(path) != identity)
            fail("文件暂不可读，请等写入完成后重试。");
        Item item{QUuid::createUuid().toString(QUuid::WithoutBraces),
                  path,
                  batch,
                  kind,
                  check.size(),
                  QDateTime::currentMSecsSinceEpoch()};
        stamps.insert(item.id, identity);
        auto next = rows;
        next.append(item);
        try {
            save(next);
        } catch (...) {
            stamps.remove(item.id);
            throw;
        }
        rows = next;
        return item;
    }
    QTemporaryFile stage(QDir(files).filePath(".incoming-XXXXXX"));
    snapshot(source, stage, progress);
    return insert(stage, f.fileName(), batch, kind);
}

QString Shelf::exportFile(const QString &id, const QString &folder, const Progress &progress) const {
    const auto source = paths({id}).first();
    const auto dest = QDir::fromNativeSeparators(folder);
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(dest))
        fail("另存位置必须是本机普通目录。");
#endif
    const auto canonical = QFileInfo(dest).canonicalFilePath();
    if (canonical.isEmpty() || !QFileInfo(canonical).isDir() || redirected(dest) ||
        canonical.compare(base, Qt::CaseInsensitive) == 0 ||
        canonical.startsWith(base + "/", Qt::CaseInsensitive))
        fail("请选取暂存区以外的本地文件夹。");
    QTemporaryFile stage(QDir(canonical).filePath(".yfbox-XXXXXX"));
    snapshot(source, stage, progress);
    if (!stage.flush() || stage.error() != QFileDevice::NoError)
        fail("另存失败，请检查磁盘空间。");
    stage.close();
    paths({id});
    const auto path = unused(canonical, QFileInfo(source).fileName());
    if (!stage.rename(path))
        fail("另存失败，请检查文件名、目录权限及磁盘空间。");
    stage.setAutoRemove(false);
    return path;
}

Item Shelf::addImage(const QImage &image, const QString &batch, bool fromDrag) {
    validate();
    QTemporaryFile stage(QDir(files).filePath(".incoming-XXXXXX"));
    if (image.isNull() || image.width() > 32000 || image.height() > 32000 ||
        qint64(image.width()) * image.height() > 48000000 || !stage.open() || !image.save(&stage, "PNG"))
        fail("无法保存剪贴板图片。");
    return insert(stage,
                  (fromDrag ? "拖入图片-" : "截图-") +
                      QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".png",
                  batch, fromDrag ? "bitmap" : "shot");
}

QList<Item> Shelf::select(const QStringList &ids) const {
    validate();
    if (ids.size() == 1) {
        const auto found =
            std::find_if(rows.cbegin(), rows.cend(), [&](const Item &row) { return row.id == ids.first(); });
        if (found == rows.cend())
            fail("所选记录已失效，请重新选择。");
        return {*found};
    }
    QHash<QString, Item> byId;
    byId.reserve(rows.size());
    for (const auto &item : rows)
        byId.insert(item.id, item);
    QList<Item> result;
    for (const auto &id : ids) {
        if (!byId.contains(id))
            fail("所选记录重复或已失效，请重新选择。");
        result.append(byId.take(id));
    }
    return result;
}

QStringList Shelf::paths(const QStringList &ids) const {
    QStringList out;
    for (const auto &item : select(ids)) {
        if (item.reference())
            checkReference(item.path);
        if (stamp(item.path) != stamps.value(item.id))
            fail("文件已被修改或替换，请核对后重新添加。");
        out.append(item.path);
    }
    return out;
}

void Shelf::mark(const QStringList &ids, Mark which, bool value) {
    if (ids.isEmpty())
        return;
    select(ids);
    const QSet<QString> targets(ids.cbegin(), ids.cend());
    auto next = rows;
    for (auto &item : next) {
        if (!targets.contains(item.id))
            continue;
        switch (which) {
            case History:
                item.history = value;
                break;
            case Pinned:
                item.pinned = value;
                break;
            case Starred:
                item.starred = value;
                break;
            case Shared:
                item.shared = value;
                break;
        }
    }
    save(next);
    rows = next;
}

QStringList Shelf::expired(qint64 now, int hours) const {
    QStringList found;
    if (hours != 1 && hours != 24 && hours != 168)
        return found;
    for (const auto &item : rows)
        if (item.canExpire() && item.added <= now - hours * 3600000LL)
            found << item.id;
    return found;
}

void Shelf::reorder(const QStringList &ids) {
    if (ids.size() != rows.size())
        fail("排序必须包含所有暂存项。");
    const auto next = select(ids);
    save(next);
    rows = next;
}

Shelf::State Shelf::state(const QString &id) const {
    const auto row = select({id}).first();
    if (row.reference()) {
        try {
            checkReference(row.path);
        } catch (...) {
            return State::Missing;
        }
    }
    if (!QFileInfo::exists(row.path) && !redirected(row.path))
        return State::Missing;
    try {
        return stamp(row.path) == stamps.value(id) ? State::Available : State::Changed;
    } catch (const std::runtime_error &) {
        return State::Changed;
    }
}

void Shelf::forgetAnomaly(const QString &id) {
    if (state(id) == State::Available)
        fail("副本正常，不能按异常记录移除。");
    auto next = rows;
    next.removeIf([&](const Item &item) { return item.id == id; });
    save(next);
    stamps.remove(id);
    rows = next;
}

void Shelf::forgetMissing(const QString &id) {
    const auto record = select({id}).first();
    if (record.reference())
        checkReference(record.path);
    if (QFileInfo::exists(record.path) || redirected(record.path))
        fail("副本仍然存在，未移除记录。");
    forgetAnomaly(id);
}

void Shelf::trash(const QString &id) {
    checkIndex();
    const auto item = select({id}).first();
    if (item.protectedItem())
        fail("请先取消收藏或固定，再进行清理。");
    if (item.reference()) {
        auto next = rows;
        next.removeIf([&](const Item &entry) { return entry.id == id; });
        save(next);
        stamps.remove(id);
        rows = next;
        return;
    }
    const auto path = paths({id}).first();
    if (QFileInfo(path).absolutePath() != files || !safeName(QFileInfo(path).fileName()))
        fail("只能清理暂存区内的副本。");
#ifdef Q_OS_WIN
    if (!WinFiles::recycle(path, stamps.value(id)))
        fail("无法确认移入回收站，已停止清理。请检查暂存目录和系统回收站。");
#else
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (!QFile::supportsMoveToTrash())
        fail("系统不支持回收站，已保留副本。");
#endif
    if (!QFile::moveToTrash(path))
        fail("系统回收站不可用，未尝试永久删除。");
#endif
    auto next = rows;
    next.removeIf([&](const Item &item) { return item.id == id; });
    try {
        save(next);
        stamps.remove(id);
        rows = next;
    } catch (...) {
        fail("副本已移到回收站，但索引更新失败。请检查磁盘空间。");
    }
}
