#include "../src/convert.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <cstdio>
#include <stdexcept>

namespace {
void check(bool ok, const char *msg) {
    if (!ok)
        throw std::runtime_error(msg);
}
QByteArray bytes(const QString &path) {
    QFile f(path);
    check(f.open(QIODevice::ReadOnly), "read test file");
    return f.readAll();
}
template <class F> void reject(F op, const char *description) {
    try {
        op();
    } catch (const std::runtime_error &) {
        return;
    }
    throw std::runtime_error(description);
}
} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    // A supplied trusted DOCX should see the same per-user engine setting as the app.
    app.setApplicationName("YFBox");
    try {
        QTemporaryDir work;
        check(work.isValid(), "temp directory");
        auto folder = [&](const QString &leaf) {
            const QString path = work.filePath(leaf);
            check(QDir().mkpath(path), "create output directory");
            return path;
        };
        const QString a = work.filePath("试卷 02.PNG"), b = work.filePath("试卷 10.bmp");
        QImage x(128, 64, QImage::Format_ARGB32);
        x.fill(Qt::transparent);
        x.setPixelColor(64, 32, Qt::red);
        check(x.save(a, "PNG"), "save PNG");
        QImage y(64, 128, QImage::Format_RGB32);
        y.fill(Qt::blue);
        check(y.save(b, "BMP"), "save BMP");
        const auto beforeA = bytes(a), beforeB = bytes(b);
        check(Convert::isImage(a) && Convert::isImage(b) && !Convert::isImage("test.svg"), "image formats");
        check(Convert::isOffice("test.DoCx") && Convert::isOffice("T.xlsx") && Convert::isOffice("T.PPTX") &&
                  !Convert::isOffice("test.docm"),
              "office formats");
        const auto jpegDir = folder("JPG");
        const QString jpg = Convert::reencode(a, jpegDir, "jpg");
        QImage jpeg(jpg);
        check(jpeg.size() == x.size() && jpeg.pixelColor(0, 0).red() > 245 &&
                  jpeg.pixelColor(0, 0).green() > 245 && jpeg.pixelColor(0, 0).blue() > 245,
              "JPEG white matte");
        const auto oldJpg = bytes(jpg);
        reject([&] { Convert::reencode(a, jpegDir, "jpg"); }, "overwrote an existing output");
        check(bytes(jpg) == oldJpg, "JPEG modified");
        const QString png = Convert::reencode(a, folder("PNG"), "png");
        check(QImage(png).pixelColor(0, 0).alpha() == 0, "PNG alpha");
        reject([&] { Convert::reencode(a, folder("badformat"), "gif"); }, "invalid output format");
        const QString pdf = Convert::imagesToPdf({b, a}, folder("PDF"));
        const auto raw = bytes(pdf);
        check(QFileInfo(pdf).isAbsolute() && raw.startsWith("%PDF-") && raw.trimmed().endsWith("%%EOF"),
              "PDF header or trailer");
        check(raw.count("/Type /Page\n") + raw.count("/Type /Page\r") + raw.count("/Type /Page ") == 2,
              "expected two Qt PDF pages");
        const auto bad = work.filePath("损坏.png");
        QFile f(bad);
        check(f.open(QIODevice::WriteOnly) && f.write("bad") == 3, "create broken input");
        f.close();
        const auto failure = folder("failure");
        reject([&] { Convert::imagesToPdf({a, bad, b}, failure); }, "accepted broken image batch");
        reject([&] { Convert::imagesToPdf({}, failure); }, "accepted empty batch");
        reject([&] { Convert::reencode(bad, failure, "png"); }, "accepted bad PNG");
        const auto doc = work.filePath("fake.docx");
        check(QFile::copy(bad, doc), "copy fake document");
        reject([&] { Convert::officeToPdf(doc, failure, doc); }, "accepted untrusted executable path");
        check(QDir(failure).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty(),
              "left partial output after conversion failure");
        check(beforeA == bytes(a) && beforeB == bytes(b) && bytes(bad) == "bad", "source changed");
        std::puts("PASS: JPG white, PNG alpha, 2 PDF pages, bad batch rollback, no overwrite, engine guard, "
                  "originals");
        if (app.arguments().size() == 2) {
            const auto supplied = app.arguments().at(1);
            const auto original = bytes(supplied);
            const auto result = Convert::officeToPdf(supplied, folder("Office"), Convert::officePath());
            check(bytes(result).startsWith("%PDF-") && bytes(supplied) == original, "Office PDF");
            std::puts("PASS: supplied Office input to PDF");
        } else {
            std::puts("SKIP: real LibreOffice conversion (pass one trusted .docx argument to enable)");
        }
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
