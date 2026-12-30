// The only interactive surface created by this test is the application's own strip.
// Never synthesize mouse or keyboard input on the user's desktop.
#include "edge.h"
#include "window.h"
#include <iostream>
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    prepareAppearance(app);
    QTemporaryDir temp;
    if (!temp.isValid() || !QSystemTrayIcon::isSystemTrayAvailable())
        return 2;
    Shelf shelf(temp.filePath("launch"));
    shelf.load();
    Window w(shelf, true, true);
    const auto fg = GetForegroundWindow();
    w.launch(false);
    QMimeData fileData;
    const auto path = temp.filePath("交接 01.txt");
    QFile sample(path);
    if (!sample.open(QIODevice::WriteOnly | QIODevice::NewOnly) || sample.write("test bytes") != 10)
        return 2;
    sample.close();
    fileData.setUrls({QUrl::fromLocalFile(path)});
    auto closeTray = [&] {
        auto *tray = w.findChild<QSystemTrayIcon *>();
        if (!tray || !tray->contextMenu()) {
            app.exit(4);
            return;
        }
        for (auto *a : tray->contextMenu()->actions())
            if (a->text() == "退出") {
                a->trigger();
                return;
            }
        app.exit(5);
    };
    const auto handle = w.edgePanel()->winId();
    auto enter = [&] {
        auto *strip = w.edgePanel();
        QDragEnterEvent e(strip->rect().center(), Qt::CopyAction | Qt::MoveAction, &fileData, Qt::LeftButton,
                          Qt::NoModifier);
        QElapsedTimer elapsed;
        elapsed.start();
        QApplication::sendEvent(strip, &e);
        std::cout << "enter_ms=" << elapsed.elapsed() << " accepted=" << e.isAccepted() << std::endl;
        return e.isAccepted() && e.dropAction() == Qt::CopyAction && strip->isExpanded() &&
               handle == strip->winId() && !w.isVisible() && shelf.items().isEmpty() &&
               !w.findChild<QListWidget *>();
    };
    QTimer::singleShot(640, &app, [&] {
        auto *strip = w.edgePanel();
        const auto id = HWND(strip->winId());
        RECT r{};
        const auto screen = strip->screen()->availableGeometry();
        const auto scale = strip->devicePixelRatioF();
        const auto ratio = qRound(15 * scale);
        const auto actual = GetWindowRect(id, &r);
        const bool focused = GetForegroundWindow() == id;
        const bool ok = actual && IsWindowVisible(id) && !w.isVisible() && !focused &&
                        (GetWindowLongPtrW(id, GWL_EXSTYLE) & WS_EX_TOPMOST) &&
                        strip->size() == QSize(15, 126) && strip->geometry().right() == screen.right() &&
                        qAbs(r.right - r.left - ratio) <= 1 && GetPropW(HWND(w.winId()), L"YFBox.MainWindow");
        std::cout << "visible=" << IsWindowVisible(id) << " width=" << (r.right - r.left)
                  << " height=" << (r.bottom - r.top) << " scale=" << scale
                  << " focusUnchanged=" << (fg == GetForegroundWindow()) << " stripFocused=" << focused
                  << " mainVisible=" << w.isVisible() << " result=" << ok << std::endl;
        if (!ok || w.findChild<QListWidget *>()) {
            app.exit(3);
            return;
        }
        if (!app.arguments().contains("--drop")) {
            closeTray();
            return;
        }
        if (!enter()) {
            app.exit(7);
            return;
        }
        if (app.arguments().size() == 3 && !strip->grab().save(app.arguments().last())) {
            app.exit(8);
            return;
        }
        QDragLeaveEvent leave;
        QApplication::sendEvent(strip, &leave);
        QTimer::singleShot(360, &app, [&] {
            auto *strip = w.edgePanel();
            if (strip->isExpanded() || !enter()) {
                app.exit(9);
                return;
            }
            QDropEvent drop(QPointF(strip->rect().center()), Qt::CopyAction | Qt::MoveAction, &fileData,
                            Qt::LeftButton, Qt::NoModifier);
            QElapsedTimer watch;
            watch.start();
            QApplication::sendEvent(strip, &drop);
            std::cout << "drop_return_ms=" << watch.elapsed() << " accepted=" << drop.isAccepted() << std::endl;
            if (!drop.isAccepted() || drop.dropAction() != Qt::CopyAction || handle != strip->winId()) {
                app.exit(10);
                return;
            }
            auto *timer = new QTimer(&w);
            QObject::connect(timer, &QTimer::timeout, &w, [&, timer, watch] {
                if (w.isWorking())
                    return;
                timer->stop();
                const auto data = shelf.items();
                if (data.size() != 1 || data[0].reference() || !QFile::exists(path) ||
                    !w.edgePanel()->isExpanded() || w.isVisible()) {
                    app.exit(11);
                    return;
                }
                QFile copy(data[0].path);
                if (!copy.open(QFile::ReadOnly) || copy.readAll() != "test bytes") {
                    app.exit(12);
                    return;
                }
                std::cout << "ready_after_drop_ms=" << watch.elapsed()
                          << " PASS lazy attach, cancellation, original" << std::endl;
                closeTray();
            });
            timer->start(30);
        });
    });
    QTimer::singleShot(20000, &app, [&] { app.exit(6); });
    return app.exec();
}
