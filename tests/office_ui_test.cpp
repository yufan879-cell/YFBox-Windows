// Explicitly run on known synthetic samples. No account, network or clipboard operations.
#include "window.h"
#include "convert.h"
#include <iostream>

namespace {
void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
QByteArray bytes(const QString &path) {
    QFile f(path);
    check(f.open(QIODevice::ReadOnly), "read input");
    return f.readAll();
}
QPushButton *button(QWidget *root, const QString &name) {
    for (auto *b : root->findChildren<QPushButton *>())
        if (b->isVisible() && b->text() == name && b->isEnabled())
            return b;
    return nullptr;
}
void settle(Window &window) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (window.isWorking() && elapsed.elapsed() < 405000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 15);
        QThread::msleep(3);
    }
    check(!window.isWorking(), "timeout");
    QCoreApplication::processEvents();
}
void command(Window &window, const QString &mode, const QDir &output, bool cancel) {
    auto *go = button(&window, "文档转 PDF");
    check(go, "no document action");
    bool prompt = false;
    QTimer::singleShot(140, &window, [&] {
        auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!d)
            return;
        auto *list = d->findChild<QComboBox *>();
        auto *yes = button(d, "开始转换");
        auto *no = button(d, "取消");
        if (!list || !yes || !no) {
            d->reject();
            return;
        }
        int index = mode == "auto" ? list->findData("auto") : list->findData(Convert::officePath());
        if (mode == "auto" && index < 0 && list->count() == 1)
            index = 0;
        if (index < 0) {
            d->reject();
            return;
        }
        list->setCurrentIndex(index);
        prompt =
            (d->windowTitle() == "文档转 PDF") && (cancel || d->grab().save(output.filePath("engine.png")));
        std::cout << "UI engine " << list->currentText().toUtf8().constData() << " cancel=" << cancel
                  << std::endl;
        if (cancel)
            no->click();
        else
            yes->click();
    });
    go->click();
    check(prompt, "engine confirmation not shown");
}
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("YFBox");
    prepareAppearance(app);
    try {
        const auto a = app.arguments();
        check(a.size() == 4 && QStringList{"auto", "libre", "repeat", "partial"}.contains(a.at(2)),
              "Usage: office_ui_test SAMPLES auto|libre|repeat|partial NEW_OUTPUT");
        const QDir source(a.at(1)), output(a.at(3));
        check(!output.exists() && QDir().mkpath(output.absolutePath()), "use a new output directory");
        QTemporaryDir temp;
        check(temp.isValid(), "test shelf");
        Shelf shelf(temp.filePath("暂存"));
        shelf.load();
        Window window(shelf, false);
        window.show();
        QStringList paths;
        QList<QByteArray> inputs;
        for (const auto &pattern : {"*.docx", "*.xlsx", "*.pptx"}) {
            const auto names = source.entryList({pattern}, QDir::Files | QDir::NoSymLinks);
            check(names.size() == 1, "need exactly three synthetic samples");
            const auto path = source.absoluteFilePath(names.first());
            paths << path;
            inputs << bytes(path);
            const auto engine = a.at(2) == "auto" ? Convert::preferredEngine(path) : Convert::officePath();
            std::cout << pattern << " "
                      << (engine == Convert::nativeOffice() ? "Microsoft Office" : "LibreOffice") << std::endl;
        }
        const bool partial = a.at(2) == "partial";
        if (partial || a.at(2) == "repeat") {
            const auto doc = paths.first();
            paths.clear();
            inputs.clear();
            for (int i = 0; i < (partial ? 3 : 6); ++i) {
                const auto name = temp.filePath(QString("文档 样例 %1.docx").arg(i + 1));
                if (partial && i == 1) {
                    QFile bad(name);
                    check(bad.open(QIODevice::WriteOnly) && bad.write("broken") == 6, "bad fixture");
                } else
                    check(QFile::copy(doc, name), "duplicate fixture");
                paths << name;
                inputs << bytes(name);
            }
            check(Convert::officeGroupSize(paths, 0, Convert::officePath()) == paths.size(),
                  "shared process grouping");
        }
        const int count = paths.size();
        QStringList errors;
        QTimer warnings;
        QObject::connect(&warnings, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                errors << box->text();
                std::cerr << "UI warning: " << box->text().toUtf8().constData() << '\n';
                box->reject();
            }
        });
        warnings.start(100);
        window.addFiles(paths);
        settle(window);
        check(window.ids().size() == count && errors.isEmpty(), "import");
        command(window, a.at(2), output, true);
        check(!window.isWorking() && shelf.items().size() == count, "cancellation changed shelf");
        command(window, a.at(2), output, false);
        settle(window);
        const auto items = shelf.items();
        if (partial) {
            check(errors.size() == 1 && errors.first().contains("文档 样例 2.docx") && items.size() == 5 &&
                      items[3].path.endsWith("1.pdf") && items[4].path.endsWith("3.pdf") &&
                      window.ids().isEmpty(),
                  "bad document not reported or wrong results selected");
            for (int i = 0; i < 3; ++i)
                check(bytes(paths[i]) == inputs[i] && bytes(items[i].path) == inputs[i], "partial originals");
            for (int i = 3; i < 5; ++i)
                shelf.exportFile(items[i].id, output.absolutePath());
            std::cout << "PASS: isolated failed input, preserved valid siblings, no misleading selection\n";
            return 0;
        }
        check(errors.isEmpty() && items.size() == 2 * count && window.ids().size() == count,
              "results not selected");
        const auto ids = window.ids();
        for (int i = 0; i < count; ++i) {
            check(items[i + count].kind == "result" && items[i + count].id == ids[i] &&
                      QFileInfo(items[i + count].path).completeBaseName() ==
                          QFileInfo(paths[i]).completeBaseName(),
                  "order or name");
            check(bytes(paths[i]) == inputs[i] && bytes(items[i].path) == inputs[i], "source changed");
            const auto saved = shelf.exportFile(ids[i], output.absolutePath());
            check(bytes(saved).startsWith("%PDF-") && bytes(saved).trimmed().endsWith("%%EOF"),
                  "PDF structure");
        }
        check(window.grab().save(output.filePath("results.png")), "UI capture");
        Shelf again(shelf.root());
        again.load();
        check(again.paths(ids) == shelf.paths(ids), "results lost on reload");
        std::cout << "PASS: GUI cancel, " << count
                  << " separate PDFs, result selection, export and reload, originals unchanged\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Office UI failure: " << e.what() << '\n';
        return 1;
    }
}
