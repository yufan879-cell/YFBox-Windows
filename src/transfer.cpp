#include "transfer.h"
#include "inbox.h"
#include <QRegularExpression>
#include "streams.h"
#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPixmap>
#include <QUrl>

namespace Transfer {
Content classify(const QMimeData *data) {
    if (!data)
        return Content::Unavailable;
    // Some Windows data objects advertise URLs via a virtual-file converter.
    // Require explicit URL enumeration for precedence over file descriptors.
    if (data->formats().contains("text/uri-list") && data->hasUrls())
        return Content::Files;
#ifdef Q_OS_WIN
    if (Streams::offered(data))
        return Content::Streams;
#endif
    for (const auto &name : data->formats())
        if (name.contains("FileGroupDescriptor", Qt::CaseInsensitive) ||
            name.contains("FileContents", Qt::CaseInsensitive))
            return Content::Unavailable;
    if (data->hasImage() || data->hasFormat("image/png") ||
        data->hasFormat("application/x-qt-windows-mime;value=\"PNG\""))
        return Content::Image;
    return Content::Unavailable;
}

QStringList paths(const QMimeData *data) {
    QStringList result;
    if (!data)
        return result;
    for (const auto &url : data->urls()) {
        if (!url.isLocalFile() || !url.host().isEmpty() || url.hasQuery() || url.hasFragment())
            return {};
        const auto file = QDir::fromNativeSeparators(url.toLocalFile());
        if (!QDir::isAbsolutePath(file) || file.startsWith("//"))
            return {};
#ifdef Q_OS_WIN
        if (!WinFiles::localDrive(file))
            return {};
#endif
        result << file;
    }
    result.removeDuplicates();
    return result;
}

bool resemblesCard(const QMimeData *data) {
    if (!data)
        return false;
    for (const auto &f : data->formats()) {
        if (f.contains("FileGroupDescriptor", Qt::CaseInsensitive) ||
            f.contains("FileContents", Qt::CaseInsensitive) || f.contains("FileNameW", Qt::CaseInsensitive) ||
            (f.contains("file", Qt::CaseInsensitive) &&
             (f.contains("wechat", Qt::CaseInsensitive) || f.contains("weixin", Qt::CaseInsensitive))))
            return true;
    }
    if (!data->hasText())
        return false;
    const auto text = data->text().trimmed().left(1024);
    const auto lines = text.split(QRegularExpression("[\\r\\n\\t]"), Qt::SkipEmptyParts);
    for (const auto &line : lines)
        if (!line.contains("://") && Inbox::category(line.trimmed()) != "其他")
            return true;
    return false;
}

QImage image(const QMimeData *data) {
    if (!data)
        return {};
    QImage result;
    if (data->hasImage()) {
        const auto v = data->imageData();
        result = qvariant_cast<QImage>(v);
        if (result.isNull() && v.canConvert<QPixmap>())
            result = qvariant_cast<QPixmap>(v).toImage();
    }
    if (result.isNull()) {
        for (const auto &type : {"image/png", "application/x-qt-windows-mime;value=\"PNG\""}) {
            if (!data->hasFormat(type))
                continue;
            auto bytes = data->data(type);
            if (bytes.isEmpty() || bytes.size() > 128 * 1024 * 1024)
                continue;
            QBuffer buffer(&bytes);
            if (!buffer.open(QIODevice::ReadOnly))
                continue;
            QImageReader reader(&buffer, "png");
            reader.setAutoDetectImageFormat(false);
            const auto size = reader.size();
            if (size.isEmpty() || size.width() > 32000 || size.height() > 32000 ||
                qint64(size.width()) * size.height() > 48000000)
                continue;
            result = reader.read();
            if (!result.isNull())
                break;
        }
    }
    if (result.isNull() || qint64(result.width()) * result.height() > 48000000 || result.width() > 32000 ||
        result.height() > 32000)
        return {};
    result.setDevicePixelRatio(1);
    return result;
}

QMimeData *outgoing(const QStringList &paths) {
    auto *mime = new QMimeData;
    QList<QUrl> urls;
    for (const auto &path : paths)
        urls << QUrl::fromLocalFile(path);
    mime->setUrls(urls);
#ifdef Q_OS_WIN
    // Qt's Windows URL converter supplies CF_HDROP. Also state the Shell's
    // preferred effect explicitly, so a target does not infer a same-drive move.
    mime->setData("application/x-qt-windows-mime;value=\"Preferred DropEffect\"", QByteArray("\1\0\0\0", 4));
#endif
    return mime;
}

QString help() {
    return "未收到完整文件。请在微信点下载，或从「微信」页选择已下载文件。";
}

std::shared_ptr<Lease> hold(const QStringList &sources) {
    auto lease = std::make_shared<Lease>();
#ifdef Q_OS_WIN
    // A chat client can remove a temporary attachment when Drop returns. Hold a
    // bounded set of readable, local files until the worker finishes copying.
    for (const auto &path : sources.mid(0, 64)) {
        if (!WinFiles::localDrive(path) || !WinFiles::ordinaryFolder(QFileInfo(path).absolutePath()))
            continue;
        const auto native = WinFiles::nativePath(path);
        const auto attr = GetFileAttributesW(WinFiles::wide(native));
        if (attr == INVALID_FILE_ATTRIBUTES ||
            attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_OFFLINE))
            continue;
        WinFiles::Handle handle(CreateFileW(WinFiles::wide(native), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (handle)
            lease->handles.push_back(std::move(handle));
    }
#else
    Q_UNUSED(sources);
#endif
    return lease;
}
} // namespace Transfer
