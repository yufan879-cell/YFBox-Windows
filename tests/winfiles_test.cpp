#include "shelf.h"
#include "winfiles.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUuid>
#include <iostream>
#include <future>
#include <QThread>
#include <QElapsedTimer>
#include <QSemaphore>
#include <atomic>
#include <shlobj.h>

namespace {
class OutOfSpace final : public QTemporaryFile {
  public:
    using QTemporaryFile::QTemporaryFile;

  protected:
    qint64 writeData(const char *, qint64) override {
        setErrorString("simulated disk full");
        return -1;
    }
};
int count = 0;
void check(bool condition, const char *reason) {
    if (!condition)
        throw std::runtime_error(reason);
    ++count;
}
void write(const QString &path, const QByteArray &bytes) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.flush())
        throw std::runtime_error("write fixture");
}
QByteArray read(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw std::runtime_error("read fixture");
    return f.readAll();
}
template <class F> void reject(F call, const char *why) {
    try {
        call();
    } catch (const std::runtime_error &) {
        ++count;
        return;
    }
    throw std::runtime_error(why);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir tmp;
        check(tmp.isValid(), "scratch folder");
        const auto root = tmp.filePath("测试 用户/暂存");
        const auto target = tmp.filePath("交付");
        const auto original = tmp.filePath("题目 - 第 1 份.txt");
        const auto source = QByteArray("local synthetic fixture");
        const auto ads = QStringLiteral(":Zone.Identifier");
        const auto origin =
            QByteArray("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=https://example.invalid/test\r\n");
        check(QDir().mkpath(target), "create export");
        write(original, source);
        write(original + ads, origin);
        Shelf s(root);
        s.load();
        const auto a = s.addFile(original, "1");
        check(read(a.path) == source && read(a.path + ads) == origin, "lost zone during import");
        const auto b = s.exportFile(a.id, target);
        check(read(b) == source && read(b + ads) == origin, "lost zone during export");
        write(b, "mine");
        const auto c = s.exportFile(a.id, target);
        check(c != b && read(b) == "mine" && read(c) == source && read(c + ads) == origin, "export collision");
        reject([&] { s.exportFile(a.id, root + "/files"); }, "export into shelf");
        reject([&] { s.addFile(original + ads, "2"); }, "ADS as input");
        reject([&] { s.addFile("//example.invalid/share/a.txt", "2"); }, "UNC as input");
        for (const auto &ext : {"lnk", "url", "scf", "website", "search-ms", "library-ms"}) {
            const auto path = tmp.filePath(QString("模拟快捷方式.") + ext);
            write(path, "not a shortcut");
            reject([&] { s.addFile(path, "2"); }, "shortcut");
        }
        auto script = tmp.filePath("不可运行的样例.cmd");
        write(script, "");
        write(script + ads, origin);
        auto marked = s.addFile(script, "3");
        check(read(marked.path + ads) == origin && read(s.exportFile(marked.id, target) + ads) == origin,
              "marked script");
        const auto longName = tmp.filePath(QString(183, QChar(0x6559)) + " 02.txt");
        write(longName, "long");
        auto longFile = s.addFile(longName, "4");
        check(read(s.exportFile(longFile.id, target)) == "long", "long path");
        {
            WinFiles::Handle writer(CreateFileW(WinFiles::wide(WinFiles::nativePath(original)), GENERIC_WRITE,
                                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                                nullptr));
            check(bool(writer), "open writer");
            reject([&] { s.addFile(original, "bad"); }, "active writer accepted");
        }
        const auto large = tmp.filePath("大文件.bin");
        write(large, QByteArray(6 * 1024 * 1024, '@'));
        reject([] { WinFiles::requireSpace(511, 512, 0); }, "quota preflight");
        reject([] { WinFiles::requireSpace(512, 512, 1); }, "zone quota");
        reject(
            [] {
                WinFiles::requireSpace(std::numeric_limits<qint64>::max(), std::numeric_limits<qint64>::max(),
                                       1);
            },
            "quota overflow");
        WinFiles::requireSpace(513, 512, 1);
        {
            OutOfSpace noSpace(tmp.filePath("disk-full-XXXXXX"));
            reject([&] { WinFiles::copyInto(large, noSpace, {}); }, "write error did not stop copy");
        }
        check(QDir(tmp.path()).entryList({"disk-full-*"}, QDir::Files | QDir::Hidden).isEmpty() &&
                  read(large) == QByteArray(6 * 1024 * 1024, '@'),
              "disk-full rollback");
        int calls = 0;
        const auto kept = s.addFile(large, "5", "copy", [&](qint64 done, qint64 total) {
            if (++calls == 1) {
                WinFiles::Handle attempt(CreateFileW(WinFiles::wide(WinFiles::nativePath(large)), GENERIC_WRITE,
                                                     FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                                     0, nullptr));
                check(!attempt && GetLastError() == ERROR_SHARING_VIOLATION, "write during snapshot");
            }
            check(total == 6 * 1024 * 1024 && done > 0 && done <= total, "progress values");
        });
        check(calls >= 6 && read(large) == read(kept.path), "multi-block snapshot");
        const auto readIndexHandle = [&] {
            WinFiles::Handle h(CreateFileW(WinFiles::wide(WinFiles::nativePath(root + "/index.json")),
                                           GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
            check(bool(h), "open monitor handle with no delete sharing");
            return h;
        };
        {
            const auto before = read(root + "/index.json");
            const auto folder = QDir(root + "/files");
            const auto names = folder.entryList(QDir::Files | QDir::Hidden);
            const auto rows = s.items().size();
            auto lock = readIndexHandle();
            reject([&] { s.addFile(original, "permanent-lock"); }, "index lock bypassed");
            check(read(root + "/index.json") == before &&
                      folder.entryList(QDir::Files | QDir::Hidden) == names && s.items().size() == rows,
                  "index contention rollback");
        }
        {
            auto delayed = std::async(std::launch::async, [h = readIndexHandle()]() mutable {
                QThread::msleep(75);
                h.reset();
            });
            const auto after = s.addFile(original, "brief-lock");
            delayed.get();
            check(read(after.path) == source && read(after.path + ads) == origin,
                  "short index contention not recovered");
        }
        {
            Shelf other(tmp.filePath("竞争写入"));
            other.load();
            const auto first = other.addFile(original, "original");
            const auto index = other.root() + "/index.json";
            WinFiles::Handle writer(
                CreateFileW(WinFiles::wide(WinFiles::nativePath(index)), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
            check(bool(writer), "index change fixture");
            auto changed = std::async(std::launch::async, [h = std::move(writer)]() mutable {
                QThread::msleep(35);
                DWORD written = 0;
                const bool ok = WriteFile(h.get(), "external", 8, &written, nullptr) && written == 8 &&
                                SetEndOfFile(h.get()) && FlushFileBuffers(h.get());
                h.reset();
                return ok;
            });
            reject([&] { other.addFile(original, "writer"); }, "overwrote changed index during retry");
            check(changed.get() && read(index) == "external" && read(first.path) == source &&
                      other.items().size() == 1,
                  "lost data across index change");
        }
        {
            Shelf watched(tmp.filePath("持续观察"));
            watched.load();
            watched.addFile(original, "base");
            const auto index = WinFiles::nativePath(watched.root() + "/index.json");
            std::atomic_bool done{false};
            QSemaphore entered;
            auto observer = std::async(std::launch::async, [&] {
                QElapsedTimer timer;
                timer.start();
                int intervals = 0;
                while (!done && timer.elapsed() < 5000) {
                    WinFiles::Handle reader(CreateFileW(WinFiles::wide(index), GENERIC_READ,
                                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                                        OPEN_EXISTING, 0, nullptr));
                    if (reader) {
                        if (!intervals++)
                            entered.release();
                        QThread::msleep(12);
                        reader.reset();
                    }
                    QThread::msleep(7);
                }
                return intervals;
            });
            try {
                check(entered.tryAcquire(1, 2500), "repeated index reader setup");
                for (int i = 0; i < 24; ++i)
                    watched.addFile(original, "monitor");
            } catch (...) {
                done = true;
                throw;
            }
            done = true;
            check(observer.get() > 0, "index reader absent");
            watched.load();
            check(watched.items().size() == 25 && read(watched.items().last().path) == source,
                  "repeated contention lost a file");
        }
        const auto oldIndex = read(root + "/index.json");
        reject(
            [&] {
                s.addFile(large, "interrupted", "copy",
                          [](qint64, qint64) { throw std::runtime_error("injected interruption"); });
            },
            "injected failure");
        check(read(root + "/index.json") == oldIndex &&
                  QDir(root + "/files").entryList({".incoming-*"}, QDir::Files | QDir::Hidden).isEmpty(),
              "partial copy left");
        check(QFile::rename(original, original + ".moved") && QFile::remove(original + ".moved"),
              "withdraw fixture");
        s.load();
        check(read(s.paths({a.id}).first()) == source && read(a.path + ads) == origin,
              "snapshot after withdrawal");
        reject([&] { s.forgetAnomaly(a.id); }, "forgot healthy item");
        const auto link = tmp.filePath("hard-link");
        check(CreateHardLinkW(WinFiles::wide(WinFiles::nativePath(link)),
                              WinFiles::wide(WinFiles::nativePath(a.path)), nullptr),
              "hard-link fixture");
        reject([&] { s.paths({a.id}); }, "handed out hard link");
        reject([&] { s.trash(a.id); }, "recycled hard link");
        check(QFile::remove(link), "unlink temporary second name");
        write(a.path, "changed content by another app");
        check(s.state(a.id) == Shelf::State::Changed, "detect modified");
        reject([&] { s.trash(a.id); }, "removed changed file");
        s.forgetAnomaly(a.id);
        check(read(a.path) == "changed content by another app" && read(c) == source, "forget touched data");
        check(!WinFiles::mayRecycle(0) && !WinFiles::mayRecycle(TSF_COPY_CREATION_TIME) &&
                  WinFiles::mayRecycle(TSF_DELETE_RECYCLE_IF_POSSIBLE),
              "must veto permanent deletion");
        if (app.arguments().contains("--recycle")) {
            const auto testFile =
                tmp.filePath("YFBox-验收-" + QUuid::createUuid().toString(QUuid::Id128) + ".txt");
            write(testFile, "synthetic recycle fixture");
            const auto row = s.addFile(testFile, "bin");
            std::cout << "Recycling only fixture " << QFileInfo(row.path).fileName().toUtf8().constData()
                      << std::endl;
            s.trash(row.id);
            check(!QFileInfo::exists(row.path) && read(testFile) == "synthetic recycle fixture",
                  "recycle only fixture");
            check(QDir(root + "/files").entryList({".recycle-*"}, QDir::Files | QDir::Hidden).isEmpty(),
                  "backup not retired");
        }
        if (app.arguments().size() == 3 && app.arguments().at(1) == "--junction") {
            const auto path = QDir::fromNativeSeparators(app.arguments().at(2));
            check(QFileInfo(path).isJunction(), "junction fixture");
            reject([&] { s.addFile(path + "/target.txt", "bad"); }, "source ancestor");
            reject([&] { s.exportFile(kept.id, path); }, "export ancestor");
            reject([&] { Shelf linked(path + "/shelf"); }, "shelf ancestor");
        }
        write(root + "/index.json", "{corrupt");
        reject([&] { s.addFile(large, "after-damage"); }, "overwrite external index");
        reject([&] { s.trash(kept.id); }, "recycle after index damage");
        check(read(root + "/index.json") == "{corrupt" && QFileInfo::exists(kept.path), "damage preservation");
        std::cout << "Windows files OK: " << count << " checks\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Windows files FAIL: " << e.what() << '\n';
        return 1;
    }
}
