#include "native_helpers.h"
#include "studio.h"

namespace {
void pump(int ms = 75) {
    QEventLoop l;
    QTimer::singleShot(ms, &l, &QEventLoop::quit);
    l.exec();
}
void press(QWidget *root, QString name) {
    for (auto *b : root->findChildren<QPushButton *>())
        if ((b->text() == name || b->accessibleName() == name) && b->isVisible() && b->isEnabled()) {
            b->click();
            return;
        }
    throw std::runtime_error(("unavailable: " + name).toStdString());
}
void drag(QWidget *w, QPoint from, QPoint to) {
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
        const auto p = type == QEvent::MouseButtonPress ? from : to;
        QMouseEvent e(type, p, w->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(w, &e);
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        isolate();
        QApplication app(argc, argv);
        prepareAppearance(app);
        QTemporaryDir temp;
        const QDir samples(app.arguments().at(1));
        const auto captures = app.arguments().value(2);
        check(temp.isValid() && (captures.isEmpty() || QDir().mkpath(captures)), "working folder");
        // Populate on disk before the first window exists. The initial view
        // must have one row per record before applying its history filter.
        const auto resume = temp.filePath("保留的暂存");
        QStringList saved;
        {
            Shelf initial(resume);
            initial.load();
            saved << initial.addFile(samples.filePath("试卷 01.png"), "a", "wechat").id;
            saved << initial.addFile(samples.filePath("试卷 02.jpg"), "b", "reference").id;
            initial.mark({saved.first()}, Shelf::History, true);
            initial.mark({saved.last()}, Shelf::Pinned, true);
        }
        const QString indexPath = QDir(resume).filePath("index.json");
        const auto before = read(indexPath);
        {
            Shelf reopened(resume);
            reopened.load();
            Window old(reopened, false, true);
            old.launch(true);
            pump();
            auto *existing = old.findChild<QListWidget *>();
            auto *mode = old.findChild<QComboBox *>("stationFilter");
            check(existing && mode && old.ids(false) == saved && old.ids().isEmpty(), "restored all rows");
            check(existing->isRowHidden(0) && !existing->isRowHidden(1), "restored history leaked");
            mode->setCurrentIndex(1);
            check(!existing->isRowHidden(0) && existing->isRowHidden(1), "history not restored");
            check(reopened.items().last().pinned && reopened.paths(saved).size() == 2, "persisted state");
            old.hide();
        }
        check(before == read(indexPath), "reopening changed index");
        std::cout << "PASS reopening a nonempty shelf with history, pinned reference and WeChat snapshot"
                  << std::endl;
        Shelf store(temp.filePath("资料"));
        store.load();
        Window w(store, false);
        w.show();
        auto snap = [&](const QString &name, QWidget *what = nullptr) {
            if (!what)
                what = &w;
            pump();
            if (!captures.isEmpty())
                check(what->grab().save(captures + "/" + name + ".png"), "screenshot failed");
            std::cout << name.toStdString() << " " << what->width() << "x" << what->height() << " @"
                      << what->devicePixelRatioF() << std::endl;
            for (auto *b : what->findChildren<QPushButton *>())
                if (b->isVisible() && !b->text().isEmpty() &&
                    (b->width() + 1 < b->fontMetrics().horizontalAdvance(b->text()) +
                                          (b->icon().isNull() ? 0 : b->iconSize().width()))) {
                    std::cout << "  narrow control " << b->text().toStdString() << " " << b->width() << "/"
                              << b->sizeHint().width() << std::endl;
                }
            for (auto *s : what->findChildren<QScrollArea *>())
                if (s->isVisible() && s->horizontalScrollBar()->maximum() > 0)
                    std::cout << "  overflow " << s->horizontalScrollBar()->maximum() << "px" << std::endl;
        };
        auto modal = [&](QString name, std::function<void(QDialog *)> inspect) {
            std::exception_ptr failure;
            bool called = false;
            QTimer timer;
            timer.setSingleShot(true);
            QObject::connect(&timer, &QTimer::timeout, &w, [&] {
                auto *dlg = qobject_cast<QDialog *>(app.activeModalWidget());
                called = true;
                try {
                    check(dlg != nullptr, "missing modal");
                    inspect(dlg);
                } catch (...) {
                    failure = std::current_exception();
                }
                if (dlg && dlg->isVisible())
                    dlg->reject();
            });
            timer.start(125);
            press(&w, name);
            if (failure)
                std::rethrow_exception(failure);
            check(called, "expected dialog");
        };
        snap("home");
        auto *list = w.findChild<QListWidget *>();
        auto *filter = w.findChild<QComboBox *>("stationFilter");
        auto *search = w.findChild<QLineEdit *>("stationSearch");
        check(list && filter && search, "station");
        const auto one = samples.filePath("试卷 01.png");
        const auto two = samples.filePath("试卷 02.jpg");
        const auto original = read(one);
        w.addFiles({two, one}, {}, false, "wechat");
        settle(w);
        check(w.ids().size() == 2, "select import");
        pump(300);
        snap("station");
        search->setText("01");
        check(w.ids().size() == 1 && list->isRowHidden(0), "search deselect");
        press(&w, "取消全选");
        check(w.ids().isEmpty(), "clear visible");
        press(&w, "全选");
        check(w.ids().size() == 1, "select only visible");
        w.naturalOrder();
        check(list->item(0)->text().contains("02"), "sorted hidden item");
        search->clear();
        filter->setCurrentIndex(1);
        check(w.ids().isEmpty() && list->isRowHidden(1), "archive filter");
        filter->setCurrentIndex(0);
        list->selectAll();
        auto ids = w.ids();
        w.openPage(1);
        snap("convert");
        auto *order = w.findChild<QListWidget *>("processOrder");
        auto *op = w.findChild<QComboBox *>("operation");
        check(order && op && order->count() == 2 && op->findData("pdf") >= 0, "image actions");
        press(&w, "按名称排序");
        check(order->item(0)->text().contains("01") && ids == w.ids(), "temporary ordering");
        w.openPage(2);
        snap("flows");
        auto *flows = w.findChild<QListWidget *>("flowPresets");
        check(flows && flows->count() == 9, "preset count");
        modal("编辑", [&](QDialog *dlg) {
            snap("edit-flow", dlg);
            press(dlg, "保存");
        });
        check(flows->count() == 10, "editing preset should save a new workflow");
        w.openPage(3);
        snap("copies");
        auto *copies = w.findChild<QListWidget *>("ownedCopies");
        check(copies && copies->count() == 2, "owned copies");
        w.openPage(4);
        snap("cache");
        w.openPage(5);
        snap("components");
        if (Pipeline::hasPack()) {
            if (!Pipeline::hasMedia()) {
                check(Pipeline::missingComponents("frame", {}) &&
                          Pipeline::missingComponents("image-jpg", {"sample.HEIC"}) &&
                          !Pipeline::missingComponents("pack7", {}) &&
                          !Pipeline::missingComponents("image-avif", {"sample.png"}),
                      "per-format component requirements");
                modal("下载组件", [&](QDialog *dlg) {
                    auto *box = qobject_cast<QMessageBox *>(dlg);
                    check(box && box->defaultButton() && box->defaultButton()->text() == "取消",
                          "download is opt-in");
                });
                check(!Pipeline::hasMedia(), "declining starts no download");
                if (app.arguments().contains("--fetch-media")) {
                    modal("下载组件", [&](QDialog *dlg) { press(dlg, "下载并校验"); });
                    settle(w, 610000);
                    check(Pipeline::hasMedia(), "optional media installation");
                    check(w.ids() == ids, "preserve selected files after component download");
                }
            }
            press(&w, "校验扩展组件");
            settle(w);
            check(w.ids() == ids, "preserve selected files after component verification");
        }
        modal("设置", [&](QDialog *dlg) {
            for (auto *c : dlg->findChildren<QCheckBox *>())
                if (c->text().contains("剪贴板"))
                    check(!c->isChecked(), "capture opt in");
            snap("settings", dlg);
        });
        modal("打赏", [&](QDialog *dlg) { snap("donate", dlg); });
        w.openPage(1);
        op->setCurrentIndex(op->findData("pdf"));
        w.findChild<QLineEdit *>("outputName")->setText("试卷合并");
        press(&w, "开始处理");
        settle(w);
        check(w.ids().size() == 1 && list->isVisible(), "auto return");
        check(read(store.paths(w.ids()).first()).startsWith("%PDF-"), "new PDF");
        snap("result");
        list->setCurrentRow(1);
        check(w.ids().size() == 1, "markup source");
        const auto staged = store.paths(w.ids()).first();
        modal("标注", [&](QDialog *dlg) {
            auto *view = dlg->findChild<QWidget *>("markupSurface");
            check(view, "missing annotation area");
            auto center = view->rect().center();
            press(dlg, "遮挡");
            drag(view, center - QPoint(45, 25), center + QPoint(45, 25));
            press(dlg, "画笔");
            drag(view, center - QPoint(48, 68), center + QPoint(24, -32));
            press(dlg, "矩形");
            drag(view, center - QPoint(38, 68), center + QPoint(38, -28));
            press(dlg, "马赛克");
            drag(view, center + QPoint(-56, 35), center + QPoint(56, 62));
            snap("markup", dlg);
            press(dlg, "裁剪");
            drag(view, center - QPoint(87, 92), center + QPoint(87, 92));
            press(dlg, "旋转");
            press(dlg, "撤销");
            press(dlg, "重做");
            press(dlg, "保存新副本");
        });
        settle(w);
        check(w.ids().size() == 1 && read(staged) == original && read(one) == original,
              "edited source changed");
        QImage result(store.paths(w.ids()).first());
        check(!result.isNull() && result.size() != QImage(one).size() &&
                  result.pixelColor(result.rect().center()) == QColor("#111827"),
              "reversible redaction or bad crop");
        snap("updated");
        w.resize(690, 500);
        for (int n = 0; n < 6; ++n) {
            w.openPage(n);
            w.resize(690, 500);
            snap("narrow-" + QString::number(n));
        }
        std::cout << "PASS station filters, six panels, local sort, custom preset, multi-image PDF, "
                     "annotation, originals\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL studio: " << e.what() << std::endl;
        return 1;
    }
}
