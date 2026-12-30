#include "inbox.h"
#include "shelf.h"
#include <QDirIterator>
#include <QImageReader>
#include <QStandardPaths>
#include <QRegularExpression>
#include <algorithm>
#ifdef Q_OS_WIN
#include "winfiles.h"
#endif

namespace Inbox {
namespace {
bool within(const QString &file, const QString &dir) {
    return !dir.isEmpty() && (file.compare(dir, Qt::CaseInsensitive) == 0 ||
                              file.startsWith(QDir::cleanPath(dir) + "/", Qt::CaseInsensitive));
}
bool allowed(const QFileInfo &f) {
    static const QSet<QString> blocked{
        "lnk",      "url",  "scf",  "website", "library-ms", "search-ms", "partial", "crdownload",
        "download", "part", "temp", "tmp",     "dat",        "db",        "db-shm",  "db-wal"};
    return Shelf::validName(f.fileName()) && !f.fileName().startsWith("~$") && !f.fileName().startsWith('.') &&
           !blocked.contains(f.suffix().toLower());
}
bool diskItem(const QString &path, bool folder) {
#ifdef Q_OS_WIN
    const DWORD a = GetFileAttributesW(WinFiles::wide(WinFiles::nativePath(path)));
    if (a == INVALID_FILE_ATTRIBUTES ||
        a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_SYSTEM |
             FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_DEVICE))
        return false;
    return bool(a & FILE_ATTRIBUTE_DIRECTORY) == folder;
#else
    return !QFileInfo(path).isSymLink();
#endif
}
bool finishedContent(const QString &file, qint64 length) {
    if (length <= 0)
        return false;
    const auto ext = QFileInfo(file).suffix().toLower();
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = f.read(32);
    if (head.isEmpty() || !f.seek(qMax<qint64>(0, length - 65558)))
        return false;
    const QByteArray tail = f.read(65558);
    if (ext == "pdf")
        return head.contains("%PDF-") && tail.contains("%%EOF");
    if (QStringList{"docx", "xlsx", "pptx", "odt", "ods", "odp", "zip"}.contains(ext))
        return head.startsWith("PK") && tail.contains("PK\x05\x06");
    if (ext == "png")
        return head.startsWith("\x89PNG\r\n\x1a\n") && tail.contains("IEND\xae\x42\x60\x82");
    if (ext == "jpg" || ext == "jpeg")
        return head.startsWith("\xff\xd8") && tail.contains("\xff\xd9");
    if (ext == "gif")
        return head.startsWith("GIF8") && tail.endsWith(';');
    if (ext == "webp")
        return head.startsWith("RIFF") && head.mid(8, 4) == "WEBP";
    return f.error() == QFileDevice::NoError;
}
} // namespace
bool partial(const QString &path) {
    static const QRegularExpression re(
        R"(\.(tmp|temp|part|download|partial|crdownload|downloading|!qb|td|wxdl)$)",
        QRegularExpression::CaseInsensitiveOption);
    return re.match(path).hasMatch();
}
bool temporary(const QString &path) {
    static const QRegularExpression ephemeral(
        R"((?:^|/)(?:temp|tmp|cache|caches|inetcache|filecache|downloads|下载|tempfiles|wxcache|attachments|qqfile_recv|filestorage)(?:/|$))",
        QRegularExpression::CaseInsensitiveOption);
    const auto p = QDir::fromNativeSeparators(path);
    return ephemeral.match(p).hasMatch() || within(p, QDir::tempPath()) ||
           within(p, QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
}
bool wechat(const QString &path, const QString &connected) {
    static const QRegularExpression re(
        R"((?:^|/)(?:xwechat_files|wechat files|wechatfiles|weixin files|wechat|weixin|wechatapp|微信(?:下载|文件)?|wxid_[^/]*)(?:/|$))",
        QRegularExpression::CaseInsensitiveOption);
    const auto p = QDir::fromNativeSeparators(path);
    return within(p, connected) || re.match(p).hasMatch();
}
bool snapshotRequired(const QString &path, const QString &connected, const QString &shelf) {
    const auto p = QDir::fromNativeSeparators(path);
    if (within(p, shelf) || temporary(p) || wechat(p, connected))
        return true;
#ifdef Q_OS_WIN
    if (!WinFiles::localDrive(p) ||
        GetDriveTypeW(WinFiles::wide(QDir::toNativeSeparators(p.left(3)))) != DRIVE_FIXED)
        return true;
#endif
    return false;
}
QString category(const QString &path) {
    const auto ext = QFileInfo(path).suffix().toLower();
    if (QStringList{"png", "jpg", "jpeg", "bmp", "gif", "webp", "tiff", "tif", "heic", "heif", "avif", "ico"}
            .contains(ext))
        return "图片";
    if (ext == "pdf")
        return "PDF";
    if (QStringList{"docx", "xls", "xlsx", "ppt", "pptx", "doc", "csv", "wps", "et", "dps", "odt", "ods", "odp",
                    "rtf", "txt", "md", "html", "htm"}
            .contains(ext))
        return "文档";
    if (QStringList{"mp4", "mov", "mkv", "webm", "avi", "m4v", "mpeg", "mpg", "flv"}.contains(ext))
        return "视频";
    if (QStringList{"mp3", "wav", "aac", "flac", "m4a", "opus", "ogg", "wma"}.contains(ext))
        return "音频";
    if (QStringList{"zip", "7z", "rar", "gz", "tar", "xz"}.contains(ext))
        return "压缩包";
    return "其他";
}
bool canBrowse(const QString &folder, bool chat) {
    if (folder.isEmpty() || folder.startsWith("//") || !QDir::isAbsolutePath(folder) ||
        QDir::cleanPath(folder) != folder)
        return false;
    if (chat && (QDir(folder).isRoot() || folder.compare(QDir::homePath(), Qt::CaseInsensitive) == 0))
        return false;
    if (chat) {
        const auto leaf = QFileInfo(folder).fileName().toLower();
        if (QStringList{"xwechat_files", "wechat files", "weixin", "weixin files", "wechat", "appdata",
                        "windows", "users", "programdata", "msg", "db_storage", "msgattach", "cache"}
                .contains(leaf) ||
            leaf.startsWith("wxid_"))
            return false;
    }
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(folder))
        return false;
#endif
    const QFileInfo info(folder);
    return info.isDir() && !info.isSymLink() && info.isReadable();
}

Page scan(const QString &folder, bool chat, const Stop &cancel) {
    Page out;
    if (!canBrowse(folder, chat)) {
        out.error = chat ? "请选择具体的 File 或下载目录，不可选择账号根目录。" : "目录不可用，或为链接目录。";
        return out;
    }
    QList<QPair<QString, int>> pending{{folder, 0}};
    int seen = 0, folders = 0;
    while (!pending.isEmpty()) {
        const auto visit = pending.takeFirst();
        if (!canBrowse(visit.first, chat))
            continue;
        ++folders;
        QDirIterator it(visit.first, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        while (it.hasNext()) {
            if (cancel && cancel->load())
                return {};
            if (++seen > 12000 || folders > 300) {
                out.limited = true;
                break;
            }
            it.next();
            const QFileInfo f = it.fileInfo();
            if (f.isSymLink() || f.isJunction() || !diskItem(f.filePath(), f.isDir()))
                continue;
            if (f.isDir()) {
                if (chat) {
                    if (visit.second < 3 && pending.size() < 300 &&
                        !QStringList{"cache", "db_storage", "msg", "msgattach", "temp", "thumb", "avatar",
                                     "log", "plugins", "backup"}
                             .contains(f.fileName().toLower()))
                        pending.append({f.filePath(), visit.second + 1});
                } else
                    out.entries << Entry{f.filePath(), 0, f.lastModified().toMSecsSinceEpoch(), true};
            } else if (f.isFile() && allowed(f) && !partial(f.filePath()) && (!chat || f.size() > 0)) {
                out.entries << Entry{f.filePath(), f.size(), f.lastModified().toMSecsSinceEpoch()};
            }
        }
        if (out.limited)
            break;
    }
    std::sort(out.entries.begin(), out.entries.end(), [](const Entry &a, const Entry &b) {
        if (a.folder != b.folder)
            return a.folder;
        if (a.modified != b.modified && !a.folder)
            return a.modified > b.modified;
        return QString::compare(a.path, b.path, Qt::CaseInsensitive) < 0;
    });
    return out;
}

Check check(const QString &path, bool verifyContent) {
    Check result;
    const QFileInfo f(path);
    if (partial(path) || !Shelf::validName(f.fileName()))
        return result;
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(f.absolutePath()))
        return result;
    WinFiles::Handle h(CreateFileW(WinFiles::wide(WinFiles::nativePath(path)), GENERIC_READ, FILE_SHARE_READ,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !WinFiles::inspect(h.get(), info) || !WinFiles::matchesPath(h.get(), path))
        return result;
    result.stamp = WinFiles::identity(info);
    result.bytes = (qint64(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
#else
    if (!f.isFile() || !f.isReadable() || f.isSymLink())
        return result;
    result.stamp = QString::number(f.lastModified().toMSecsSinceEpoch()) + "/" + QString::number(f.size());
    result.bytes = f.size();
#endif
    result.complete = result.bytes > 0 && (!verifyContent || finishedContent(path, result.bytes));
    return result;
}
bool Pending::observe(const Check &value, qint64 now) {
    if (done || expired)
        return false;
    if (now - start >= 60000) {
        expired = true;
        issue = "等待已超时，请在微信完成下载后重试，或手动选取原件。";
        return false;
    }
    if (!value.complete || value.stamp.isEmpty()) {
        issue = "正在等候下载完成";
        samples = 0;
        lastStamp.clear();
        return false;
    }
    if (lastStamp != value.stamp) {
        samples = 1;
        lastStamp = value.stamp;
        observed = now;
        issue = "正在核对文件大小与写入状态";
        return false;
    }
    if (++samples >= 2 && now - observed >= 600) {
        done = true;
        return true;
    }
    return false;
}
} // namespace Inbox
