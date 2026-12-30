#include "window.h"
#include "winfiles.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
void check(bool ok, const char *what) {
    if (!ok)
        throw std::runtime_error(what);
}
QByteArray digest(const QString &path) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QFile file(path);
    check(file.open(QIODevice::ReadOnly) && hash.addData(&file), "hash fixture");
    return hash.result();
}
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    prepareAppearance(app);
    try {
        QTemporaryDir scratch;
        check(scratch.isValid(), "test root");
        constexpr int MiB = 1024 * 1024;
        const int amount = app.arguments().contains("--large") ? 256 : 64;
        const auto available = QStorageInfo(scratch.path()).bytesAvailable();
        check(available > MiB * (amount * 2 + 80), "not enough free space for stress fixtures");
        const auto path = scratch.filePath("模拟微信 临时附件 - 大文件.dat");
        QFile file(path);
        check(file.open(QIODevice::NewOnly | QIODevice::WriteOnly), "create fixture");
        for (int i = 0; i < amount; ++i) {
            const QByteArray block(MiB, char(i));
            check(file.write(block) == block.size(), "write fixture");
        }
        check(file.flush(), "flush fixture");
        file.close();
        const auto before = digest(path);
        Shelf shelf(scratch.filePath("接收 区"));
        shelf.load();
        Window window(shelf, false);
        window.show();
        QCoreApplication::processEvents();
        QMimeData files;
        files.setUrls({QUrl::fromLocalFile(path)});
        QTimer tick;
        tick.setInterval(5);
        tick.setTimerType(Qt::PreciseTimer);
        int beats = 0;
        qint64 previous = 0, largest = 0;
        QElapsedTimer clock;
        QObject::connect(&tick, &QTimer::timeout, [&] {
            const auto now = clock.elapsed();
            ++beats;
            largest = qMax(largest, now - previous);
            previous = now;
        });
        clock.start();
        tick.start();
        check(window.receive(&files) && window.isWorking(), "receive large file");
        const auto returned = clock.elapsed();
        check(!window.receive(&files), "busy drop was not rejected");
        WinFiles::Handle withdrawal(CreateFileW(WinFiles::wide(WinFiles::nativePath(path)), DELETE,
                                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                                OPEN_EXISTING, 0, nullptr));
        check(!withdrawal && GetLastError() == ERROR_SHARING_VIOLATION, "temporary source lease");
        while (window.isWorking() && clock.elapsed() < 60000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }
        const auto elapsed = clock.elapsed();
        tick.stop();
        largest = qMax(largest, elapsed - previous);
        std::cout << "MiB=" << amount << " receive_return_ms=" << returned << " complete_ms=" << elapsed
                  << " heartbeat_count=" << beats << " max_ui_gap_ms=" << largest << std::endl;
        check(!window.isWorking() && shelf.items().size() == 1, "copy timeout/duplicate");
        check(elapsed < 30 || beats > 0, "event loop did not run during copy");
        const auto kept = shelf.items().first();
        check(kept.bytes == qint64(MiB) * amount && digest(path) == before && digest(kept.path) == before,
              "file integrity");
        check(QFile::rename(path, path + ".gone"), "lease not released");
        Shelf reopened(shelf.root());
        reopened.load();
        check(reopened.paths({kept.id}).first() == kept.path && digest(kept.path) == before,
              "reload after withdrawal");
        std::cout
            << "PASS: UI heartbeat, bounded source lease, busy rejection, SHA-256, withdrawal and reload\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Stress FAIL: " << e.what() << "\n";
        return 1;
    }
}
