#include "convert.h"
#include "shelf.h"
#include "winoffice.h"
#include "winfiles.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>

namespace {
void check(bool ok, const char *what) {
    if (!ok)
        throw std::runtime_error(what);
}
QByteArray contents(const QString &file) {
    QFile f(file);
    check(f.open(QIODevice::ReadOnly), "read");
    return f.readAll();
}
void put(const QString &file, const QByteArray &value) {
    QFile f(file);
    check(f.open(QIODevice::NewOnly | QIODevice::WriteOnly) && f.write(value) == value.size(), "write fixture");
}
void verifyLegacy(const QDir &input, const QString &engine, const QString &out) {
    check(Convert::trustedOfficePath(engine), "expected the signed LibreOffice executable");
    check(!out.isEmpty() && !QFileInfo::exists(out) && QDir().mkpath(out), "new output directory required");
    QTemporaryDir work;
    check(work.isValid(), "temp");
    Shelf shelf(work.filePath("shelf"));
    shelf.load();
    for (const auto &ext : {"doc", "xls", "ppt", "odt", "ods", "odp", "rtf"}) {
        const auto original = input.filePath(QString("sample-%1.%1").arg(ext));
        const auto before = contents(original);
        check(Convert::isOffice(original) && !before.isEmpty(), "test input");
        const auto copy = shelf.addFile(original, "compatibility");
        const auto output = Convert::officeToPdf(copy.path, work.path(), engine);
        const auto stored = shelf.addFile(output, "compatibility", "result");
        const auto pdf = contents(shelf.exportFile(stored.id, out));
        check(pdf.startsWith("%PDF-") && pdf.trimmed().endsWith("%%EOF") && contents(original) == before &&
                  contents(copy.path) == before,
              "document changed or corrupt PDF");
        std::cout << "PASS " << ext << " -> PDF " << pdf.size() << " bytes, original unchanged" << std::endl;
    }
}
void jobTest(const QString &directory) {
    QProcess unrelated;
    unrelated.start(QCoreApplication::applicationFilePath(), {"--wait-only"});
    check(unrelated.waitForStarted(5000), "unrelated start");
    bool timedOut = false;
    try {
        WinOffice::run(QCoreApplication::applicationFilePath(), {"--test-parent"}, directory, 1600);
    } catch (const std::exception &e) {
        timedOut = QString::fromUtf8(e.what()).contains("超时");
    }
    const auto child = contents(QDir(directory).filePath("child.txt")).trimmed().toULong();
    WinFiles::Handle process(OpenProcess(SYNCHRONIZE, FALSE, DWORD(child)));
    const bool stopped = !process || WaitForSingleObject(process.get(), 2000) == WAIT_OBJECT_0;
    const bool otherRunning = unrelated.state() == QProcess::Running;
    unrelated.kill();
    unrelated.waitForFinished(3000);
    check(timedOut && child > 0 && stopped && otherRunning, "timeout did not contain descendants");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("YFBox");
    const auto args = app.arguments();
    if (args.value(1) == "--test-parent") {
        QProcess child;
        child.start(app.applicationFilePath(), {"--wait-only"});
        if (!child.waitForStarted(2000))
            return 4;
        put("child.txt", QByteArray::number(child.processId()));
        QThread::sleep(40);
        return 5;
    }
    if (args.value(1) == "--wait-only") {
        QThread::sleep(45);
        return 6;
    }
    try {
        if (args.size() == 5 && args[1] == "--compat") {
            verifyLegacy(QDir(QDir::fromNativeSeparators(args[2])), QDir::fromNativeSeparators(args[3]),
                         QDir::fromNativeSeparators(args[4]));
            return 0;
        }
        check(args.size() == 2 || args.size() == 4,
              "usage: office_test SAMPLES [native|SOFFICE.COM EMPTY_OUTPUT]");
        QTemporaryDir temp;
        check(temp.isValid(), "temp");
        QDir samples(QDir::fromNativeSeparators(args.at(1)));
        auto names = samples.entryList({"*.docx", "*.xlsx", "*.pptx"}, QDir::Files, QDir::Name);
        check(names.size() == 3, "expected 3 samples");
        const auto broken = temp.filePath("损坏.docx");
        put(broken, "not a real document");
        bool rejected = false;
        try {
            WinOffice::inspectPackage(broken);
        } catch (...) {
            rejected = true;
        }
        check(rejected, "fake DOCX accepted");
        const auto wrong = temp.filePath("错后缀.xlsx");
        check(QFile::copy(samples.absoluteFilePath(samples.entryList({"*.docx"}, QDir::Files).first()), wrong),
              "copy DOCX with XLSX extension");
        rejected = false;
        try {
            WinOffice::inspectPackage(wrong);
        } catch (const std::exception &e) {
            rejected = QString::fromUtf8(e.what()).contains("扩展名");
        }
        check(rejected, "mismatched document extension");
        const auto docx = samples.absoluteFilePath(samples.entryList({"*.docx"}, QDir::Files).first());
        QStringList series;
        for (int i = 0; i < 8; ++i)
            series << docx;
        check(Convert::officeGroupSize(series, 0, "local") == 6 &&
                  Convert::officeGroupSize(series, 6, "local") == 2 &&
                  Convert::officeGroupSize(series, 0, Convert::nativeOffice()) == 1 &&
                  Convert::officeGroupSize({docx, wrong}, 0, "local") == 1,
              "grouping rules");
        check(!Convert::trustedOfficePath(app.applicationFilePath()), "fake engine");
        const auto engine =
            args.value(2) == "native" ? Convert::nativeOffice() : QDir::fromNativeSeparators(args.value(2));
        if (args.size() == 2)
            jobTest(temp.path());
        else {
            check(!args.at(3).isEmpty() && !QFileInfo::exists(args.at(3)) && QDir().mkpath(args.at(3)),
                  "new output directory required");
            if (engine != Convert::nativeOffice() && engine != "auto" && engine != "prefer-native")
                check(Convert::trustedOfficePath(engine), "signature check");
        }
        Shelf shelf(temp.filePath("shelf"));
        shelf.load();
        for (const auto &name : names) {
            const auto original = samples.absoluteFilePath(name);
            const auto bytes = contents(original);
            const auto stored = shelf.addFile(original, "office-input");
            WinOffice::inspectPackage(stored.path);
            const auto ext = QFileInfo(name).suffix();
            std::cout << ext.toStdString() << " parsed, native detected=" << Convert::hasNativeOffice(original)
                      << std::endl;
            if (args.size() == 4) {
                QTemporaryDir work;
                check(work.isValid(), "work");
                const auto chosen = engine == "auto" ? Convert::preferredEngine(stored.path)
                                    : engine == "prefer-native"
                                        ? (Convert::hasNativeOffice(stored.path) ? Convert::nativeOffice()
                                                                                 : Convert::officePath())
                                        : engine;
                std::cout << "selected "
                          << (chosen == Convert::nativeOffice() ? "Microsoft Office" : "LibreOffice")
                          << std::endl;
                const auto result = Convert::officeToPdf(stored.path, work.path(), chosen);
                const auto doc = shelf.addFile(result, "office-output", "result");
                const auto exported = shelf.exportFile(doc.id, QDir::fromNativeSeparators(args.at(3)));
                check(contents(exported).startsWith("%PDF-") && contents(exported).trimmed().endsWith("%%EOF"),
                      "PDF invalid");
                check(contents(original) == bytes && contents(stored.path) == bytes, "input changed");
                std::cout << ext.toStdString() << " -> PDF, " << doc.bytes << " bytes, input unchanged\n";
            }
        }
        if (args.size() == 2)
            std::cout
                << "PASS: job timeout and child containment, unrelated survives, invalid input, OPC parsing.\n";
        else
            std::cout << "PASS: three real conversions, return to shelf and export.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Office FAIL: " << e.what() << '\n';
        return 1;
    }
}
