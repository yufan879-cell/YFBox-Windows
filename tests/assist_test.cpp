#include "native_helpers.h"
#include "chatassist.h"

using namespace ChatAssist;
namespace {
void pauseEvents(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
} // namespace
int main(int argc, char **argv) {
    try {
        isolate();
        QApplication app(argc, argv);
        prepareAppearance(app);
        QTemporaryDir sandbox;
        check(sandbox.isValid(), "test folder");
        const QString file = "习题 01.pdf";
        const QRect card(410, 150, 320, 88);
        const QPoint hit(430, 180);
        const auto title = Part{Part::Label, QRect(420, 160, 148, 23), true};
        const auto button = Part{Part::Download, QRect(655, 164, 48, 32), true};
        const auto another = Part{Part::OtherButton, QRect(530, 186, 90, 24), false};
        check(choose(file, hit, card, {title, button}) == 1, "unique visible match");
        check(choose(file, hit, card, {button, title}) == 0, "different order");
        check(choose(file, hit, card, {title, title, button}) < 0, "ambiguous filename");
        check(choose(file, hit, card, {title, button, button}) < 0, "ambiguous download");
        auto wrong = title;
        wrong.matches = false;
        check(choose(file, hit, card, {button, wrong}) < 0, "wrong filename");
        check(choose(file, hit, card, {title, another}) < 0, "no download");
        check(choose(file, hit, card, {title, button, another}) < 0, "several controls");
        check(choose(file, QPoint(5, 5), card, {title, button}) < 0, "unrelated origin");
        check(choose(file, hit, QRect(0, 0, 1150, 620), {title, button}) < 0, "too large");
        check(choose(file, hit, QRect(410, 150, 200, 88), {title, button}) < 0, "button outside");
        check(choose("../x", hit, card, {title, button}) < 0, "unsafe name");
        const auto dir = sandbox.filePath("xwechat_files/wxid_demo/msg/file/2026-12");
        const auto old = sandbox.filePath("WeChat Files/id/FileStorage/File/2026-12");
        check(QDir().mkpath(dir) && QDir().mkpath(old), "synthetic folder");
        const auto path = dir + "/" + file;
        check(eligible(path) && eligible(old + "/" + file), "missing attachment path");
        check(!eligible(sandbox.filePath(file)) && !eligible(dir + "/x.exe") && !eligible(path + ".tmp") &&
                  !eligible(dir + "/../" + file),
              "unsupported path types");
        QFile f(path);
        check(f.open(QFile::NewOnly | QFile::WriteOnly), "create empty");
        f.close();
        check(!eligible(path), "existing file");
        Ticket t{HWND(quintptr(0x12)), 221, {434, 194}, 15000, 17000};
        check(t.current(17000) && t.current(20500) && !t.current(20501) && !t.current(16999), "expiry");
        auto data = request(t, path);
        Ticket recovered;
        QString actual;
        check(decode(data, recovered, actual) && actual == path && recovered.pid == t.pid &&
                  recovered.top == t.top && recovered.origin.x == t.origin.x,
              "request roundtrip");
        check(!decode(data.left(data.size() - 1), recovered, actual) &&
                  !decode(data + "z", recovered, actual) && !decode(QByteArray(10000, 'a'), recovered, actual),
              "invalid tickets");
        Capture capture;
        check(!capture.active() && !capture.consume().pid, "disabled by default");
        check(capture.enable(true) && capture.active() && !capture.consume().pid && capture.enable(false) &&
                  !capture.active(),
              "only start with known origin");
        check(!trustedClient(QCoreApplication::applicationFilePath()), "untrusted client");
        if (app.arguments().size() > 2) {
            check(trustedClient(QDir::fromNativeSeparators(app.arguments()[2])), "verified installation");
            std::cout << "PASS signed client install, no launch or UI access\n";
        }
        QProcess p;
        p.start(QCoreApplication::applicationDirPath() + "/YFBoxAssist.exe", QStringList{});
        check(p.waitForStarted(4000), "launch helper");
        p.write(data);
        p.closeWriteChannel();
        check(p.waitForFinished(4000) && p.exitCode() == 2 && p.readAllStandardOutput().isEmpty(),
              "stale ticket");
        std::cout << "PASS source, card, timing, eligibility and one-use input checks\n";
        {
            Shelf shelf(sandbox.filePath("manual"));
            shelf.load();
            Window w(shelf, false);
            w.show();
            putDib(HWND(w.winId()));
            pauseEvents(260);
            check(shelf.items().isEmpty(), "default clipboard disabled");
            QMimeData card;
            QImage image(180, 140, QImage::Format_RGB32);
            image.fill(Qt::blue);
            card.setImageData(image);
            card.setText(file);
            check(!w.receive(&card, true) && !w.isWorking(), "untrusted preview plus filename");
            card.clear();
            card.setImageData(image);
            card.setData("application/x-qt-windows-mime;value=\"WeChatFileCard\"", "data");
            check(!w.receive(&card, true) && !w.isWorking(), "private card preview");
            card.clear();
            card.setImageData(image);
            check(w.receive(&card, true), "plain image drop");
            settle(w);
            check(shelf.items().size() == 1 && shelf.items()[0].kind == "bitmap", "dropped image flagged");
        }
        {
            Shelf shelf(sandbox.filePath("capture"));
            shelf.load();
            QSettings settings(QDir(shelf.root()).filePath("preferences.ini"), QSettings::IniFormat);
            settings.setValue("station/autoShots", true);
            settings.sync();
            Window w(shelf, false);
            w.show();
            pauseEvents(180);
            check(shelf.items().isEmpty(), "no capture on startup");
            putDib(HWND(w.winId()));
            pauseEvents(420);
            settle(w);
            check(shelf.items().size() == 1 && shelf.items().first().kind == "shot", "opt in image");
            app.clipboard()->setImage(QImage(20, 20, QImage::Format_RGB32));
            pauseEvents(230);
            check(shelf.items().size() == 1, "avoid recapturing self");
            app.clipboard()->clear();
        }
        std::cout
            << "PASS card thumbnail protection, clear bitmap label, private clipboard default off and opt-in\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL assist: " << e.what() << std::endl;
        return 1;
    }
}
