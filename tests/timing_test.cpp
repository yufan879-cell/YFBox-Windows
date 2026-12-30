// Anonymous, offline per-stage diagnostics. Measures a test process with a private shelf.
#include "window.h"
#include "edge.h"
#include <psapi.h>
#include <cstdio>

int main(int argc, char **argv) {
    QElapsedTimer tick;
    tick.start();
    auto mark = [&](const char *phase) {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                             sizeof(counters));
        std::printf("%-15s %5lld ms %5.2f MiB RSS  %5.2f MiB Private\n", phase, tick.elapsed(),
                    counters.WorkingSetSize / 1048576., counters.PrivateUsage / 1048576.);
        std::fflush(stdout);
    };
    mark("loaded");
    QApplication app(argc, argv);
    app.setApplicationName("YFBox");
    mark("QApplication");
    QTranslator translator;
    if (translator.load("qtbase_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&translator);
    mark("translator");
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 3;
    Shelf shelf(tmp.filePath("Test"));
    shelf.load();
    mark("shelf");
    if (app.arguments().contains("--bare")) {
        QWidget simple(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
        simple.setAttribute(Qt::WA_ShowWithoutActivating);
        simple.setAttribute(Qt::WA_TranslucentBackground);
        simple.setGeometry(40, 40, 15, 126);
        simple.setAcceptDrops(true);
        simple.show();
        QCoreApplication::processEvents();
        mark("basic edge");
        QSystemTrayIcon icon(glyph("logo"));
        icon.show();
        QCoreApplication::processEvents();
        mark("tray");
        return 0;
    }
    prepareAppearance(app);
    mark("appearance");
    Window w(shelf, true, !app.arguments().contains("--eager"));
    mark("Window");
    w.launch(false);
    mark("launch");
    QCoreApplication::processEvents();
    mark("idle");
    QTimer::singleShot(450, &w, [&] {
        mark("steady");
        if (app.arguments().contains("--nomerge")) {
            QFont f = app.font();
            f.setStyleStrategy(QFont::NoFontMerging);
            app.setFont(f);
        }
        if (app.arguments().contains("--nomerge") || app.arguments().contains("--font")) {
            QFontMetrics x(app.font());
            mark("font metrics");
            qInfo() << "chinese width" << x.horizontalAdvance(QString::fromUtf8("YF box · 文件站"));
            mark("font draw");
        }
        w.edgePanel()->expand(false);
        mark("panel");
        QTimer::singleShot(450, &w, [&] {
            mark("ready");
            for (auto *action : w.findChild<QSystemTrayIcon *>()->contextMenu()->actions())
                if (action->text() == "退出") {
                    action->trigger();
                    break;
                }
        });
    });
    QTimer::singleShot(12000, &app, [&] { app.exit(7); });
    return app.exec();
}
