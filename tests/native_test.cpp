#include "native_helpers.h"

int main(int argc, char **argv) {
    try {
        isolate();
        QApplication app(argc, argv);
        check(app.platformName() == "windows", "qwindows required");
        prepareAppearance(app);
        QTemporaryDir temp;
        check(temp.isValid(), "temporary directory");
        auto source = temp.filePath("来自资源管理器");
        check(QDir().mkpath(source) && QDir().mkpath(temp.filePath("目标文件夹")), "source");
        QStringList originals;
        for (const auto &name : {"试卷 01.png", "试卷 02.jpg"}) {
            const auto target = QDir(source).filePath(name);
            check(QFile::copy(QDir(app.arguments().at(1)).filePath(name), target), "copy sample");
            originals << target;
        }
        Shelf shelf(temp.filePath("隔离暂存"));
        shelf.load();
        Window w(shelf, false);
        w.show();
        settle(w);
        shellClipboard({originals.first()});
        shortcut(w, QKeySequence("Ctrl+V"));
        check(w.isWorking(), "Shell paste batch 1");
        settle(w);
        shellClipboard({originals.last()});
        w.showMini();
        auto *dropData = app.clipboard()->mimeData();
        QDragEnterEvent enter(QPoint(30, 10), Qt::CopyAction | Qt::MoveAction, dropData, Qt::LeftButton,
                              Qt::NoModifier);
        QApplication::sendEvent(&w, &enter);
        check(enter.isAccepted() && enter.dropAction() == Qt::CopyAction, "Shell mini drag enter");
        QDropEvent drop(QPointF(30, 10), Qt::CopyAction | Qt::MoveAction, dropData, Qt::LeftButton,
                        Qt::NoModifier);
        QApplication::sendEvent(&w, &drop);
        check(drop.isAccepted() && drop.dropAction() == Qt::CopyAction && w.isWorking(), "Shell drop batch 2");
        settle(w);
        click(w, "展开");
        settle(w);
        check(shelf.items().size() == 2 && shelf.items().first().batch != shelf.items().last().batch,
              "cross batch");
        w.findChild<QListWidget *>()->selectAll();
        const auto paths = shelf.paths(w.ids());
        check(paths.size() == 2 && read(paths[0]) == read(originals[0]) && read(paths[1]) == read(originals[1]),
              "Shell snapshots");
        shortcut(w, QKeySequence("Ctrl+C"));
        settle(w);
        Ref<IDataObject> files;
        require(OleGetClipboard(&files.ptr), "OLE clipboard");
        checkFileObject(files.ptr, paths);
        std::cout << "PASS: Shell IDataObject import, CF_HDROP order and Preferred DropEffect=COPY\n"
                  << std::flush;
        const auto folder = temp.filePath("目标文件夹");
        shellFolder(files.ptr, folder, false);
        check(QDir(folder).entryList(QDir::Files).isEmpty() && shelf.paths(w.ids()) == paths,
              "drag cancellation");
        shellFolder(files.ptr, folder, true);
        QElapsedTimer timer;
        timer.start();
        while (QDir(folder).entryList(QDir::Files).size() != 2 && timer.elapsed() < 8000) {
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        for (const auto &p : paths)
            check(read(QDir(folder).filePath(QFileInfo(p).fileName())) == read(p), "Shell copy contents");
        check(shelf.items().size() == 2, "unexpected shelf cleanup");
        std::cout << "PASS: native Shell folder drag leave, copy drop and byte comparison\n" << std::flush;
        putDib(HWND(w.winId()));
        shortcut(w, QKeySequence("Ctrl+V"));
        check(w.isWorking(), "DIB not available");
        settle(w);
        const auto shot = shelf.items().last();
        QImage png(shot.path);
        check(shot.kind == "shot" && png.size() == QSize(243, 101) && png.pixelColor(4, 3) == QColor(Qt::blue),
              "CF_DIB -> PNG");
        // A later clipboard write must win even when a decode is in progress.
        shortcut(w, QKeySequence("Ctrl+Shift+C"));
        check(w.isWorking(), "copy bitmap worker");
        app.clipboard()->setText("newer clipboard value");
        settle(w);
        check(app.clipboard()->text() == "newer clipboard value", "asynchronous clipboard overwrite");
        click(w, "复制图片");
        settle(w);
        check(IsClipboardFormatAvailable(CF_DIB) && !IsClipboardFormatAvailable(CF_HDROP) &&
                  app.clipboard()->image().size() == png.size() &&
                  app.clipboard()->image().pixelColor(4, 3) == QColor(Qt::blue),
              "native bitmap paste instead of file path");
        check(shelf.items().size() == 3 && w.ids() == QStringList{shot.id}, "bitmap selection changed");
        std::cout << "PASS: bitmap copy CF_DIB, no CF_HDROP, intervening clipboard write preserved.\n";
        click(w, "转 JPG");
        settle(w);
        const auto photo = shelf.items().last();
        check(photo.path.endsWith(".jpg") && QImage(photo.path).size() == png.size(), "shot JPEG");
        click(w, "复制文件");
        settle(w);
        Ref<IDataObject> jpeg;
        require(OleGetClipboard(&jpeg.ptr), "JPEG clipboard");
        checkFileObject(jpeg.ptr, {photo.path});
        shellFolder(jpeg.ptr, folder, true);
        check(read(QDir(folder).filePath(QFileInfo(photo.path).fileName())) == read(photo.path), "JPEG export");
        check(shelf.items().size() == 4 && read(paths[0]) == read(originals[0]) &&
                  read(paths[1]) == read(originals[1]),
              "snapshots lost");
        app.clipboard()->clear();
        std::cout
            << "PASS: private system CF_DIB -> shelf PNG -> JPEG -> Shell copy. Original files unchanged.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Native FAIL: " << e.what() << " (Win32 " << GetLastError() << ")\n";
        return 1;
    }
}
