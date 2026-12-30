#include "window.h"
#include "support.h"
#include "transfer.h"
#include "convert.h"
#include <cstdio>
#include <stdexcept>

namespace {
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void settle(Window &window) {
    QElapsedTimer timer;
    timer.start();
    while (window.isWorking() && timer.elapsed() < 15000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(3);
    }
    check(!window.isWorking(), "worker timed out");
    QCoreApplication::processEvents();
}
void pump(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
void clickItem(QListWidget *list, int row, Qt::KeyboardModifiers keys = {}, bool checkbox = false) {
    auto *item = list->item(row);
    list->scrollToItem(item);
    auto pos = list->visualItemRect(item).center();
    if (checkbox)
        pos.setX(17);
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, pos, list->viewport()->mapToGlobal(pos), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, keys);
        QApplication::sendEvent(list->viewport(), &event);
    }
    QCoreApplication::processEvents();
}
void verifyGroupDrag(Window &window, QListWidget *list, int row) {
    auto *files = static_cast<FileList *>(list);
    const auto original = files->dragOut;
    const auto before = window.ids();
    QStringList captured;
    files->dragOut = [&] { captured = window.ids(); };
    list->scrollToItem(list->item(row));
    const auto start = list->visualItemRect(list->item(row)).center();
    const auto end = start + QPoint(QApplication::startDragDistance() + 24, 0);
    QWidget *view = list->viewport();
    QMouseEvent press(QEvent::MouseButtonPress, start, view->mapToGlobal(start), Qt::LeftButton, Qt::LeftButton,
                      {});
    QApplication::sendEvent(view, &press);
    QMouseEvent move(QEvent::MouseMove, end, view->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, {});
    QApplication::sendEvent(view, &move);
    QMouseEvent release(QEvent::MouseButtonRelease, end, view->mapToGlobal(end), Qt::LeftButton, Qt::NoButton,
                        {});
    QApplication::sendEvent(view, &release);
    files->dragOut = original;
    check(captured == before && before.size() > 1 && window.ids() == before,
          "multi-row drag changed selection or order");
}
QPushButton *button(Window &w, const QString &name) {
    for (auto *b : w.findChildren<QPushButton *>())
        if (b->text() == name && b->isVisible())
            return b;
    throw std::runtime_error(("missing action: " + name).toStdString());
}
QImage page(int number) {
    QImage x(1120, 1530, QImage::Format_RGB32);
    x.fill(Qt::white);
    QPainter p(&x);
    p.setPen(QPen(QColor("#3666D0"), 5));
    p.drawRect(x.rect().adjusted(9, 9, -9, -9));
    QFont font;
    font.setPixelSize(56);
    font.setBold(true);
    p.setFont(font);
    p.drawText(QRect(72, 80, 960, 104), Qt::AlignLeft, "物理实验记录  /  0" + QString::number(number));
    font.setPixelSize(30);
    font.setBold(false);
    p.setFont(font);
    p.setPen(QColor("#364D75"));
    p.drawText(72, 231, number == 1 ? "第一张  ·  直线运动" : "第二张  ·  匀加速运动");
    p.drawText(72, 300, "请核对四边的蓝框、页序与下方曲线。");
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#D2DCEE"), 2));
    for (int i = 0; i <= 10; ++i) {
        p.drawLine(135 + i * 81, 430, 135 + i * 81, 1240);
        p.drawLine(135, 430 + i * 81, 945, 430 + i * 81);
    }
    p.setPen(QPen(QColor("#364D75"), 4));
    p.drawLine(135, 400, 135, 1240);
    p.drawLine(135, 1240, 970, 1240);
    p.drawText(84, 403, "x");
    p.drawText(975, 1250, "t");
    p.setPen(QPen(QColor(number == 1 ? "#2365CC" : "#008473"), 7));
    QPainterPath curve;
    curve.moveTo(135, 1240);
    for (int i = 1; i <= 800; ++i)
        curve.lineTo(135 + i, 1240 - (number == 1 ? i : i * i / 800.0));
    p.drawPath(curve);
    p.drawText(72, 1430, "YFBox    /    " + QString::number(number) + "    /    2");
    return x;
}
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    prepareAppearance(app);
    try {
        QTemporaryDir temp;
        check(temp.isValid(), "temp");
        const auto data = temp.filePath("shelf");
        const auto samples = temp.filePath("样例");
        check(QDir().mkpath(samples), "create samples");
        auto imgA = QDir(samples).filePath("试卷 01.png"), imgB = QDir(samples).filePath("试卷 02.jpg");
        check(page(1).save(imgA) && page(2).save(imgB), "sample encoding");
        if (argc == 2) {
            QDir dest(app.arguments().at(1));
            check(dest.exists() && QFile::copy(imgA, dest.filePath("试卷 01.png")) &&
                      QFile::copy(imgB, dest.filePath("试卷 02.jpg")),
                  "export example images to fresh directory");
        }
        auto qr = temp.filePath("support");
        check(Support::readCodes(qr).isEmpty(), "empty support directory");
        check(QDir().mkpath(qr), "support fixture");
        QImage marker(120, 120, QImage::Format_RGB32);
        marker.fill(Qt::blue);
        check(marker.save(qr + "/wechat.png") && marker.save(qr + "/unknown.png"), "test image");
        check(Support::readCodes(qr).size() == 1, "one allowed image");
        check(marker.scaled(50, 50).save(qr + "/alipay.png") && Support::readCodes(qr).size() == 1,
              "reject tiny image");
        check(marker.save(qr + "/alipay.png") && Support::readCodes(qr).size() == 2, "two supported images");
        Shelf shelf(data);
        shelf.load();
        Window w(shelf, false);
        w.show();
        settle(w);
        const auto base = argc >= 3 ? QFileInfo(app.arguments().at(1)).absolutePath() : QString();
        auto snapshot = [&](const QString &name) {
            if (argc >= 3) {
                pump(450);
                check(w.grab().save(base + "/" + name + ".png"), "capture window");
            }
        };
        snapshot("empty");
        QMimeData virtualFiles;
        virtualFiles.setData("application/x-qt-windows-mime;value=\"FileGroupDescriptorW\"", "dummy");
        virtualFiles.setImageData(marker);
        check(!w.receive(&virtualFiles) && !w.isWorking() && shelf.items().isEmpty(),
              "virtual attachment thumbnail");
        QMimeData remote;
        remote.setUrls({QUrl("https://example.invalid/photo.png")});
        check(!w.receive(&remote) && !w.isWorking(), "remote URL");
        QMimeData incoming;
        incoming.setUrls({QUrl::fromLocalFile(imgA), QUrl::fromLocalFile(imgB)});
        QDragEnterEvent moveOnly(QPoint(10, 10), Qt::MoveAction, &incoming, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &moveOnly);
        check(!moveOnly.isAccepted(), "move-only should be refused");
        QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction | Qt::MoveAction, &incoming, Qt::LeftButton,
                              Qt::NoModifier);
        QApplication::sendEvent(&w, &enter);
        check(enter.isAccepted() && enter.dropAction() == Qt::CopyAction, "copy-only drag enter");
        QDropEvent drop(QPointF(10, 10), Qt::CopyAction | Qt::MoveAction, &incoming, Qt::LeftButton,
                        Qt::NoModifier);
        QApplication::sendEvent(&w, &drop);
        settle(w);
        check(drop.isAccepted() && drop.dropAction() == Qt::CopyAction, "copy-only drop");
        check(w.ids().size() == 2 && shelf.items().size() == 2, "file reception and auto selection");
        auto *list = w.findChild<QListWidget *>();
        check(list, "list");
        const auto first = w.ids().first();
        clickItem(list, 0, {}, true);
        check(w.ids().size() == 1 && w.ids().first() != first, "checkbox off");
        clickItem(list, 0, {}, true);
        check(w.ids().size() == 2, "checkbox on");
        list->item(1)->setSelected(false);
        for (auto *b : w.findChildren<QPushButton *>())
            if (b->toolTip() == "下移所选项")
                b->click();
        check(w.ids(false).last() == first, "manual reorder");
        for (auto *b : w.findChildren<QPushButton *>())
            if (b->toolTip() == "上移所选项")
                b->click();
        list->selectAll();
        check(w.ids().first() == first, "restore order");
        button(w, "合成 PDF")->click();
        settle(w);
        check(shelf.items().size() == 3 && w.ids().size() == 1 && shelf.items().last().kind == "result",
              "generated PDF selected");
        const auto pdf = shelf.paths(w.ids()).first();
        check(pdf.endsWith(".pdf"), "PDF output");
        auto doc = QDir(samples).filePath("实验记录.docx");
        if (argc == 5) {
            check(QFile::copy(app.arguments().at(3), doc), "copy real test docx");
            check(QFile::copy(pdf, app.arguments().at(4)), "copy test PDF");
        } else {
            QFile placeholder(doc);
            check(placeholder.open(QIODevice::WriteOnly), "doc placeholder");
            placeholder.write("UI test fixture only");
            placeholder.close();
        }
        w.addFiles({doc});
        settle(w);
        check(button(w, "文档转 PDF") != nullptr, "office action");
        snapshot("document");
        clickItem(list, 0);
        clickItem(list, 3, Qt::ControlModifier);
        check(w.ids() == QStringList{shelf.items()[0].id, shelf.items()[3].id}, "Ctrl between batches");
        verifyGroupDrag(w, list, 3);
        clickItem(list, 0);
        clickItem(list, 2, Qt::ShiftModifier);
        check(w.ids().size() == 3, "Shift range");
        list->clearSelection();
        list->item(0)->setSelected(true);
        list->item(1)->setSelected(true);
        settle(w);
        if (argc >= 3) {
            pump(500);
            check(w.grab().save(app.arguments().at(1)), "save UI preview");
        }
        pump(350);
        check(list->item(0)->data(Qt::DecorationRole).isValid(), "visible row thumbnail");
        button(w, "小窗")->click();
        settle(w);
        check(w.height() < 150 && w.ids().size() == 2, "compact mode");
        check(!list->item(0)->data(Qt::DecorationRole).isValid(), "mini thumbnail not released");
        check(w.windowFlags().testFlag(Qt::WindowStaysOnTopHint), "mini topmost");
        if (argc >= 3)
            check(w.grab().save(app.arguments().at(2)), "save compact view");
        button(w, "展开")->click();
        settle(w);
        check(w.height() >= 450, "restore size");
        check(!w.windowFlags().testFlag(Qt::WindowStaysOnTopHint), "restore pin");
        QMimeData screenshot;
        screenshot.setImageData(marker);
        w.receive(&screenshot);
        settle(w);
        check(shelf.items().size() == 5 && shelf.items().last().kind == "shot", "image input");
        check(button(w, "复制图片") != nullptr, "inline bitmap action");
        snapshot("screenshot");
        const auto normal = w.size();
        w.resize(365, 390);
        pump(80);
        snapshot("small");
        check(list->viewport()->height() >= 120, "no room for two files at minimum window size");
        check(list->viewport()->rect().contains(list->visualItemRect(list->currentItem()).center()),
              "selected item lost after resize");
        for (auto *b : w.findChildren<QPushButton *>())
            if (b->isVisible()) {
                check(w.rect().contains(QRect(b->mapTo(&w, QPoint()), b->size())), "clipped file action");
                if (b->width() < b->sizeHint().width() - 2)
                    fprintf(stderr, "Narrow %s %s %d / %d (window %d)\n", qUtf8Printable(b->text()),
                            qUtf8Printable(b->toolTip()), b->width(), b->sizeHint().width(), w.width());
                check(b->width() >= b->sizeHint().width() - 2, "file action too narrow");
            }
        w.resize(normal);
        pump(50);
        button(w, "转 JPG")->click();
        settle(w);
        check(shelf.items().size() == 6 && shelf.items().last().path.endsWith(".jpg"), "convert screenshot");
        Shelf reloaded(data);
        reloaded.load();
        check(reloaded.paths(w.ids(false)).size() == 6, "all items readable after restart");
        const auto page10 = QDir(samples).filePath("第 10 页.png"),
                   page2 = QDir(samples).filePath("第 2 页.png");
        check(QFile::copy(imgA, page10) && QImage(imgB).save(page2, "PNG"), "sort fixtures");
        w.addFiles({page10});
        settle(w);
        w.addFiles({page2});
        settle(w);
        clickItem(list, 6);
        clickItem(list, 7, Qt::ControlModifier);
        w.naturalOrder();
        check(w.ids().size() == 2 && list->item(6)->text() == "第 2 页.png" && w.ids(false).first() == first,
              "natural numeric sort");
        w.transform("pdf", "自选名称.pdf");
        settle(w);
        check(w.ids().size() == 1 && shelf.paths(w.ids()).first().endsWith("/自选名称.pdf"), "custom name");
        const auto result = shelf.items().last();
        QTimer::singleShot(50, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (box)
                box->reject();
        });
        button(w, "清理")->click();
        check(QFileInfo::exists(result.path) && shelf.items().size() == 9, "cancel cleanup");
        QFile edit(result.path);
        check(edit.open(QIODevice::Append) && edit.write("changed") == 7, "changed copy");
        edit.close();
        QTimer::singleShot(50, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box)
                return;
            for (auto *b : box->buttons())
                if (b->text() == "仅移除记录") {
                    b->click();
                    return;
                }
            box->reject();
        });
        button(w, "清理")->click();
        check(QFileInfo::exists(result.path) && shelf.items().size() == 8, "forget without deleting");
        QMimeData raw;
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        marker.save(&buf, "PNG");
        buf.close();
        raw.setData("image/png", png);
        check(w.receive(&raw), "raw PNG accepted");
        settle(w);
        check(shelf.items().last().kind == "shot", "raw PNG output");
        std::printf("DPI scale %.2f, logical window %d x %d, screens %lld\n", w.devicePixelRatioF(), w.width(),
                    w.height(), static_cast<long long>(QApplication::screens().size()));
        std::puts(
            "PASS: donation images, receive, reorder, PDF, Office button, mini mode, screenshot, JPG, restore");
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
