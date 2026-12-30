#pragma once
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <QString>
#include <functional>
#include <utility>
class QTemporaryFile;

namespace WinFiles {
class Handle {
  public:
    Handle() = default;
    explicit Handle(HANDLE v) : value(v) {}
    ~Handle() { reset(); }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    Handle(Handle &&other) noexcept : value(std::exchange(other.value, INVALID_HANDLE_VALUE)) {}
    Handle &operator=(Handle &&other) noexcept {
        if (&other != this) {
            reset();
            value = std::exchange(other.value, INVALID_HANDLE_VALUE);
        }
        return *this;
    }
    HANDLE get() const { return value; }
    explicit operator bool() const { return value && value != INVALID_HANDLE_VALUE; }
    void reset() {
        if (*this)
            CloseHandle(value);
        value = INVALID_HANDLE_VALUE;
    }

  private:
    HANDLE value = INVALID_HANDLE_VALUE;
};

inline LPCWSTR wide(const QString &text) {
    return reinterpret_cast<LPCWSTR>(text.utf16());
}
QString verifiedPublisher(const QString &path);
QString nativePath(const QString &path);
bool localDrive(const QString &path);
bool ordinaryFolder(const QString &path);
bool matchesPath(HANDLE handle, const QString &path);
bool inspect(HANDLE file, BY_HANDLE_FILE_INFORMATION &info);
QString identity(const BY_HANDLE_FILE_INFORMATION &info);
void markDownloaded(const QString &path);
void requireSpace(qint64 available, qint64 size, qint64 markerSize);
void copyInto(const QString &source, QTemporaryFile &temp, const std::function<void(qint64, qint64)> &progress);
bool mayRecycle(DWORD flags);
bool recycle(const QString &path, const QString &identity);
} // namespace WinFiles
#endif
