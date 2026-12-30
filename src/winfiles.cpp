#include "winfiles.h"
#ifdef Q_OS_WIN
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <stdexcept>

namespace WinFiles {
QString verifiedPublisher(const QString &path) {
    const auto native = QDir::toNativeSeparators(path);
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof(file);
    file.pcwszFilePath = wide(native);
    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &file;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const auto rc = WinVerifyTrust(nullptr, &action, &trust);
    QString publisher;
    if (rc == ERROR_SUCCESS && trust.hWVTStateData) {
        auto *provider = WTHelperProvDataFromStateData(trust.hWVTStateData);
        auto *signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
        auto *certificate = signer ? WTHelperGetProvCertFromChain(signer, 0) : nullptr;
        if (certificate && certificate->pCert) {
            wchar_t subject[256]{};
            const auto n =
                CertGetNameStringW(certificate->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, subject, 256);
            if (n > 1)
                publisher = QString::fromWCharArray(subject);
        }
    }
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &action, &trust);
    return publisher;
}

QString nativePath(const QString &path) {
    return QStringLiteral("\\\\?\\") + QDir::toNativeSeparators(path);
}

bool localDrive(const QString &path) {
    const QString p = QDir::fromNativeSeparators(path);
    if (p.size() < 3 || p.mid(1, 2) != ":/" || p.indexOf(':', 2) >= 0 || p.contains(QChar::Null) ||
        p != QDir::cleanPath(p))
        return false;
    const UINT type = GetDriveTypeW(wide(QDir::toNativeSeparators(p.left(3))));
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_CDROM || type == DRIVE_RAMDISK;
}

bool ordinaryFolder(const QString &path) {
    const auto p = QDir::fromNativeSeparators(path);
    if (!localDrive(p))
        return false;
    // Check each component before descending. A junction can hide anywhere in a path.
    for (int offset = 3; offset < p.size();) {
        auto pos = p.indexOf('/', offset);
        if (pos < 0)
            pos = p.size();
        const auto part = p.left(pos);
        if (part.endsWith('.') || part.endsWith(' '))
            return false;
        const DWORD attr = GetFileAttributesW(wide(nativePath(part)));
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
            (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)))
            return false;
        offset = int(pos + 1);
    }
    return true;
}

bool matchesPath(HANDLE file, const QString &path) {
    const QString expected = nativePath(QDir::fromNativeSeparators(path));
    std::wstring actual(size_t(expected.size()) + 2, L'\0');
    const DWORD count = GetFinalPathNameByHandleW(file, actual.data(), DWORD(actual.size()), 0);
    return count > 0 && count < actual.size() &&
           expected.compare(QString::fromWCharArray(actual.data(), int(count)), Qt::CaseInsensitive) == 0;
}

bool inspect(HANDLE file, BY_HANDLE_FILE_INFORMATION &info) {
    return GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) &&
           !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                                      FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_DEVICE));
}

QString identity(const BY_HANDLE_FILE_INFORMATION &i) {
    // Keep v1 compatible with the original index.
    return QStringLiteral("%1-%2-%3-%4-%5-%6-%7")
        .arg(i.dwVolumeSerialNumber)
        .arg(i.nFileIndexHigh)
        .arg(i.nFileIndexLow)
        .arg(i.ftLastWriteTime.dwHighDateTime)
        .arg(i.ftLastWriteTime.dwLowDateTime)
        .arg(i.nFileSizeHigh)
        .arg(i.nFileSizeLow);
}

namespace {
[[noreturn]] void zoneError() {
    throw std::runtime_error("无法完整保留 Windows 下载来源标记，已停止复制。请改用本机 NTFS 目录。");
}

QByteArray zone(const QString &path) {
    const auto stream = nativePath(path) + QStringLiteral(":Zone.Identifier");
    Handle source(CreateFileW(wide(stream), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!source) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND)
            return {};
        // FAT/exFAT sources do not have NTFS named streams.
        DWORD flags = 0;
        const auto drive = QDir::toNativeSeparators(path.left(3));
        if (GetVolumeInformationW(wide(drive), nullptr, 0, nullptr, nullptr, &flags, nullptr, 0) &&
            !(flags & FILE_NAMED_STREAMS))
            return {};
        zoneError();
    }
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(source.get(), &length) || length.QuadPart <= 0 || length.QuadPart > 1024 * 1024)
        zoneError();
    QByteArray data(qsizetype(length.QuadPart), Qt::Uninitialized);
    DWORD read = 0;
    if (!ReadFile(source.get(), data.data(), DWORD(data.size()), &read, nullptr) || read != DWORD(data.size()))
        zoneError();
    return data;
}

void storeZone(const QString &path, const QByteArray &data) {
    if (data.isEmpty())
        return;
    const auto stream = nativePath(path) + QStringLiteral(":Zone.Identifier");
    Handle output(CreateFileW(wide(stream), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    DWORD written = 0;
    if (!output || !WriteFile(output.get(), data.constData(), DWORD(data.size()), &written, nullptr) ||
        written != DWORD(data.size()) || !FlushFileBuffers(output.get()))
        zoneError();
    output.reset();
    if (zone(path) != data)
        zoneError();
}
} // namespace

void markDownloaded(const QString &path) {
    storeZone(path, QByteArray("[ZoneTransfer]\r\nZoneId=3\r\n"));
}

void requireSpace(qint64 available, qint64 size, qint64 markerSize) {
    // -1 means no reliable free-space estimate. Still require every write
    // and the final flush to succeed before committing a file.
    if (available >= 0 && (available < size || available - size < markerSize))
        throw std::runtime_error("磁盘可用空间不足，未保存副本。");
}

void copyInto(const QString &source, QTemporaryFile &temp,
              const std::function<void(qint64, qint64)> &progress) {
    const auto path = QDir::fromNativeSeparators(source);
    if (!localDrive(path) || !ordinaryFolder(QFileInfo(path).absolutePath()))
        throw std::runtime_error("不接收网络位置或目录链接。请先另存到本地再拖入。");
    const auto native = nativePath(path);
    const DWORD attributes = GetFileAttributesW(wide(native));
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_OFFLINE)))
        throw std::runtime_error("附件尚未下载或不是普通文件，请先另存到本地再拖入。");
    // A writer, a delete or a replacement is never allowed to race this snapshot.
    Handle input(CreateFileW(wide(native), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (!input || !inspect(input.get(), before) || !matchesPath(input.get(), path))
        throw std::runtime_error("文件正被占用、下载中或不可读取。请等待完成，或先另存到本地再拖入。");
    const auto size = (qint64(before.nFileSizeHigh) << 32) | before.nFileSizeLow;
    const auto origin = zone(path);
    if (!temp.open())
        throw std::runtime_error("无法创建临时副本，请检查目录权限。");
    const auto free = QStorageInfo(QFileInfo(temp.fileName()).absolutePath()).bytesAvailable();
    requireSpace(free, size, origin.size());
    QByteArray block(qMax<qint64>(1, qMin<qint64>(size, 1024 * 1024)), Qt::Uninitialized);
    qint64 copied = 0;
    while (copied < size) {
        DWORD n = 0;
        if (!ReadFile(input.get(), block.data(), DWORD(block.size()), &n, nullptr) || !n ||
            temp.write(block.constData(), n) != n)
            throw std::runtime_error("复制未完成，请检查磁盘空间或等待文件下载完成。");
        copied += n;
        if (progress)
            progress(copied, size);
    }
    if (!temp.flush() || copied != size || temp.size() != size || !inspect(input.get(), after) ||
        identity(before) != identity(after) || origin != zone(path))
        throw std::runtime_error("文件有变化或未完整写入，请稍后再试。");
    storeZone(temp.fileName(), origin);
}
} // namespace WinFiles
#endif
