#include "streams.h"
#ifdef Q_OS_WIN
#include "winfiles.h"
#include "shelf.h"
#include "inbox.h"
#include <ole2.h>
#include <shlobj.h>
#include <QFile>
#include <QStorageInfo>
#include <QWindowsMimeConverter>
#include <QGuiApplication>
#include <QScopedValueRollback>
#include <QDir>
#include <QElapsedTimer>
#include <QMetaType>
#include <QVariant>
#include <algorithm>
#include <stdexcept>

// Qt exposes the source IDataObject only while servicing the MIME request.
// Consume it at release, never at DragEnter. Stage all items as a single batch.
namespace Streams {
namespace {
constexpr qint64 Limit = 256LL * 1024 * 1024;
constexpr qint64 BatchLimit = 512LL * 1024 * 1024;
const auto Mime = QStringLiteral("application/x-yfbox-ole-virtual-files");
thread_local Packet *destination = nullptr;
CLIPFORMAT descriptors() {
    static const auto format = CLIPFORMAT(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
    return format;
}
CLIPFORMAT contents() {
    static const auto format = CLIPFORMAT(RegisterClipboardFormatW(CFSTR_FILECONTENTS));
    return format;
}
struct Medium {
    STGMEDIUM value{};
    ~Medium() {
        if (value.tymed)
            ReleaseStgMedium(&value);
    }
    Medium() = default;
    Medium(const Medium &) = delete;
};
struct Lock {
    HGLOBAL memory;
    const char *bytes;
    explicit Lock(HGLOBAL h) : memory(h), bytes(static_cast<const char *>(GlobalLock(h))) {
        if (!bytes)
            throw std::runtime_error("无法读取附件缓冲区。");
    }
    ~Lock() { GlobalUnlock(memory); }
};
bool request(IDataObject *source, CLIPFORMAT type, LONG index, DWORD storage, Medium &out) {
    FORMATETC format{type, nullptr, DVASPECT_CONTENT, index, storage};
    STGMEDIUM got{};
    if (source->GetData(&format, &got) != S_OK)
        return false;
    out.value = got;
    return (got.tymed & storage) != 0;
}
struct File {
    QString name;
    qint64 size;
};
QList<File> descriptorList(IDataObject *source) {
    Medium medium;
    if (!request(source, descriptors(), -1, TYMED_HGLOBAL, medium) || !medium.value.hGlobal)
        throw std::runtime_error("附件尚未交付，请先在微信里点下载。");
    const SIZE_T bytes = GlobalSize(medium.value.hGlobal);
    if (bytes < sizeof(UINT))
        throw std::runtime_error("无法核对附件信息。");
    Lock lock(medium.value.hGlobal);
    UINT count = 0;
    memcpy(&count, lock.bytes, sizeof(UINT));
    if (!count || count > 64 || bytes < offsetof(FILEGROUPDESCRIPTORW, fgd) + count * sizeof(FILEDESCRIPTORW))
        throw std::runtime_error("附件信息不完整或单次超过 64 项。");
    QList<File> result;
    qint64 total = 0;
    for (UINT i = 0; i < count; ++i) {
        FILEDESCRIPTORW entry{};
        memcpy(&entry, lock.bytes + offsetof(FILEGROUPDESCRIPTORW, fgd) + i * sizeof(entry), sizeof(entry));
        const auto *end = std::find(entry.cFileName, entry.cFileName + MAX_PATH, L'\0');
        if (end == entry.cFileName + MAX_PATH ||
            ((entry.dwFlags & FD_ATTRIBUTES) &&
             (entry.dwFileAttributes &
              (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))))
            throw std::runtime_error("附件不是普通文件。");
        const auto name = QString::fromWCharArray(entry.cFileName, int(end - entry.cFileName));
        const auto ext = QFileInfo(name).suffix().toLower();
        if (!Shelf::validName(name) || Inbox::partial(name) ||
            QStringList{"lnk", "url", "scf", "website", "library-ms", "search-ms", "cmd", "bat", "ps1", "msi",
                        "com", "scr", "exe", "js", "jse", "vbs", "wsf", "hta", "reg"}
                .contains(ext))
            throw std::runtime_error("虚拟附件名无效或为不支持的程序文件。");
        if ((entry.dwFlags & FD_FILESIZE) && (entry.nFileSizeHigh || entry.nFileSizeLow > Limit))
            throw std::runtime_error("单份虚拟附件超过 256 MiB，请先保存到本机。");
        const auto expected = (entry.dwFlags & FD_FILESIZE) ? qint64(entry.nFileSizeLow) : -1;
        total += qMax<qint64>(0, expected);
        if (total > BatchLimit)
            throw std::runtime_error("附件总量过大，请分批另存再添加。");
        result << File{name, expected};
    }
    return result;
}
QString stage(Batch &batch, IDataObject *source, int index, const File &spec, qint64 &total,
              QElapsedTimer &timer) {
    Medium medium;
    if (!request(source, contents(), index, TYMED_ISTREAM | TYMED_HGLOBAL, medium) && !medium.value.tymed &&
        !request(source, contents(), index, TYMED_ISTREAM, medium) && !medium.value.tymed &&
        !request(source, contents(), index, TYMED_HGLOBAL, medium))
        throw std::runtime_error("对方应用没有提供附件内容。请完成下载后重试。");
    const auto dir = batch.folder.filePath(QString::number(index));
    if (!QDir().mkdir(dir))
        throw std::runtime_error("无法创建附件目录。");
    const auto path = QDir(dir).filePath(spec.name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        throw std::runtime_error("无法写入临时附件。");
    auto append = [&](const char *bytes, qint64 n) {
        if (n <= 0 || n > Limit - file.size() || n > BatchLimit - total ||
            (spec.size >= 0 && n > spec.size - file.size()) || timer.elapsed() > 60000)
            throw std::runtime_error("虚拟附件长度异常或接收超时。");
        if (file.write(bytes, n) != n)
            throw std::runtime_error("附件写入不完整，请检查空间。");
        total += n;
    };
    if (medium.value.tymed == TYMED_ISTREAM && medium.value.pstm) {
        auto *stream = medium.value.pstm;
        LARGE_INTEGER zero{};
        // Sequential sources may be non-seekable. A new stream starts at the beginning.
        stream->Seek(zero, STREAM_SEEK_SET, nullptr);
        QByteArray block(128 * 1024, Qt::Uninitialized);
        while (true) {
            ULONG n = 0;
            const auto hr = stream->Read(block.data(), ULONG(block.size()), &n);
            if (FAILED(hr) || n > ULONG(block.size()))
                throw std::runtime_error("源应用中断了附件传输。");
            if (n)
                append(block.constData(), n);
            if (hr == S_FALSE || !n)
                break;
        }
    } else if (medium.value.tymed == TYMED_HGLOBAL && medium.value.hGlobal) {
        const auto n = GlobalSize(medium.value.hGlobal);
        if (n > SIZE_T(Limit) + 64 || (spec.size >= 0 && n < SIZE_T(spec.size)))
            throw std::runtime_error("附件缓冲区不完整。");
        Lock lock(medium.value.hGlobal);
        append(lock.bytes, spec.size < 0 ? qint64(n) : spec.size);
    } else
        throw std::runtime_error("附件未提供文件流。");
    if (!file.flush() || !file.size() || (spec.size >= 0 && file.size() != spec.size))
        throw std::runtime_error("附件未下载完整，未导入。");
    file.close();
    if (!Inbox::check(path, true).complete)
        throw std::runtime_error("附件内容与文件类型不一致或不完整，请核对原件。");
    WinFiles::markDownloaded(path);
    return path;
}
} // namespace
Packet extract(IDataObject *object) {
    auto packet = std::make_shared<Batch>();
    try {
        if (!object || !packet->folder.isValid() || !WinFiles::ordinaryFolder(packet->folder.path()))
            throw std::runtime_error("附件暂存目录不可用。");
        const auto list = descriptorList(object);
        qint64 total = 0;
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < list.size(); ++i)
            packet->files << stage(*packet, object, i, list[i], total, timer);
    } catch (const std::exception &e) {
        packet->files.clear();
        packet->error = QString::fromUtf8(e.what());
    }
    return packet;
}
class Reader::Native final : public QWindowsMimeConverter {
  public:
    bool canConvertFromMime(const FORMATETC &, const QMimeData *) const override { return false; }
    bool convertFromMime(const FORMATETC &, const QMimeData *, STGMEDIUM *) const override { return false; }
    QList<FORMATETC> formatsForMime(const QString &, const QMimeData *) const override { return {}; }
    QString mimeForFormat(const FORMATETC &f) const override {
        return f.cfFormat == descriptors() ? Mime : QString();
    }
    bool canConvertToMime(const QString &type, IDataObject *data) const override {
        if (type != Mime || !data)
            return false;
        FORMATETC f{descriptors(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        return data->QueryGetData(&f) == S_OK;
    }
    QVariant convertToMime(const QString &type, IDataObject *source, QMetaType) const override {
        if (type != Mime || !destination || *destination || !source)
            return {};
        auto *receiver = destination;
        QScopedValueRollback<Packet *> guard(destination, nullptr);
        *receiver = extract(source);
        return QByteArray("yfbox");
    }
};
Reader::Reader() {
    if (QGuiApplication::platformName() == "windows")
        native = new Native;
}
Reader::~Reader() {
    delete native;
}
bool offered(const QMimeData *data) {
    if (!data)
        return false;
    const auto types = data->formats();
    if (!types.contains(Mime))
        return false;
    // A descriptor with just a thumbnail does not constitute a promised file.
    return std::any_of(types.cbegin(), types.cend(),
                       [](const QString &name) { return name.contains("FileContents", Qt::CaseInsensitive); });
}
Packet read(const QMimeData *data) {
    if (!data || destination)
        return {};
    Packet packet;
    QScopedValueRollback<Packet *> guard(destination, &packet);
    data->data(Mime);
    return packet;
}
} // namespace Streams
#endif
