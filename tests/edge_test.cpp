#include "native_helpers.h"
#include "edge.h"
#include "browser.h"

namespace {
void runLoop(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
void clickEdge(EdgePanel &edge, const QString &title) {
    for (auto *b : edge.findChildren<QPushButton *>()) {
        if (b->text() == title && b->isVisible() && b->isEnabled()) {
            b->click();
            return;
        }
    }
    throw std::runtime_error("missing edge button " + title.toStdString());
}
void mouse(EdgePanel &edge, QEvent::Type type, QPoint point) {
    QMouseEvent evt(type, QPointF(edge.mapFromGlobal(point)), QPointF(point),
                    type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                    type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&edge, &evt);
}
void verifyGeometry() {
    for (const auto &rect :
         {QRect(-1400, -120, 1400, 980), QRect(0, 0, 820, 540), QRect(1220, 125, 360, 440)}) {
        for (auto side : {EdgePanel::Right, EdgePanel::Left, EdgePanel::Top}) {
            for (double pos : {0., .08, .5, .8, 1.}) {
                auto closed = EdgePanel::frame(rect, side, pos, 126, 15, false, {});
                auto shown = EdgePanel::frame(rect, side, pos, 126, 15, true, {});
                check(rect.contains(shown) && shown.contains(closed), "expanded frame must fully cover strip");
                check(side == EdgePanel::Top    ? closed.top() == rect.top()
                      : side == EdgePanel::Left ? closed.left() == rect.left()
                                                : closed.right() == rect.right(),
                      "side not snapped");
            }
        }
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        isolate();
        QApplication app(argc, argv);
        check(app.platformName() == "windows", "qwindows");
        prepareAppearance(app);
        verifyGeometry();
        QTemporaryDir temp;
        check(temp.isValid(), "temp");
        const QDir samples(app.arguments().at(1));
        const auto source = temp.filePath("xwechat_files/wxid_test/msg/file/2026-12");
        check(QDir().mkpath(source), "create synthetic wechat");
        const auto first = QDir(source).filePath("课程报告 01.png"),
                   second = QDir(source).filePath("课程报告 02.jpg");
        check(QFile::copy(samples.filePath("试卷 01.png"), first) &&
                  QFile::copy(samples.filePath("试卷 02.jpg"), second),
              "fixtures");
        Shelf shelf(temp.filePath("接收站"));
        shelf.load();
        Window owner(shelf, false);
        owner.showEdge(false);
        runLoop(120);
        auto &edge = *owner.edgePanel();
        auto picture = [&](QString title) {
            if (app.arguments().size() < 3)
                return;
            const auto dir = app.arguments()[2];
            check(QDir().mkpath(dir), "capture dir");
            check(edge.grab().save(dir + "/" + title + ".png"), "capture");
        };
        const auto closed = edge.geometry();
        const auto hwnd = HWND(edge.winId());
        std::cout << "Strip " << closed.x() << "," << closed.y() << " " << closed.width() << "x"
                  << closed.height() << " visible=" << IsWindowVisible(hwnd) << " owner=" << owner.isVisible()
                  << " open=" << edge.isExpanded() << " scale=" << edge.devicePixelRatioF() << std::endl;
        std::cout << "Window state " << edge.isVisible() << " qt, hidden=" << edge.isHidden()
                  << " enabled=" << edge.isEnabledByUser() << " style " << std::hex
                  << GetWindowLongPtrW(hwnd, GWL_STYLE) << " ex " << GetWindowLongPtrW(hwnd, GWL_EXSTYLE)
                  << " parent " << GetParent(hwnd) << " owner " << GetWindow(hwnd, GW_OWNER) << " hwnd " << hwnd
                  << " on " << IsWindow(hwnd) << std::dec << std::endl;
        check((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0 && edge.isVisible() &&
                  !owner.isVisible() && !edge.isExpanded() && edge.width() == 15 && edge.height() == 126,
              "only 15x126 strip visible at boot");
        check((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0, "topmost");
        picture("strip");
        QEnterEvent hover(QPointF(3, 3), QPointF(3, 3), QPointF(closed.center()));
        QApplication::sendEvent(&edge, &hover);
        runLoop(220);
        check(!edge.isExpanded(), "hover opens");
        mouse(edge, QEvent::MouseButtonPress, closed.center());
        mouse(edge, QEvent::MouseButtonRelease, closed.center());
        runLoop(180);
        check(edge.isExpanded() && edge.geometry().contains(closed), "click expands");
        picture("panel-empty");
        edge.fold();
        runLoop(70);
        std::cout << "PASS geometry, non-activating strip, hover and click\n" << std::flush;
        shellClipboard({first, second});
        auto *data = app.clipboard()->mimeData();
        auto enter = [&] {
            QDragEnterEvent e(edge.rect().center(), Qt::CopyAction | Qt::MoveAction, data, Qt::LeftButton,
                              Qt::NoModifier);
            QApplication::sendEvent(&edge, &e);
            check(e.isAccepted() && e.dropAction() == Qt::CopyAction, "copy drag enter");
            runLoop(160);
            check(edge.isExpanded() && edge.geometry().contains(closed) && HWND(edge.winId()) == hwnd,
                  "drag stays on same HWND");
            check(shelf.items().isEmpty(), "read before release");
        };
        enter();
        picture("panel-drag");
        QDragLeaveEvent leave;
        QApplication::sendEvent(&edge, &leave);
        runLoop(400);
        check(shelf.items().isEmpty() && !edge.isExpanded() && edge.geometry() == closed, "cancel must fold");
        enter();
        QDropEvent drop(QPointF(edge.mapFromGlobal(closed.center())), Qt::CopyAction | Qt::MoveAction, data,
                        Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&edge, &drop);
        check(drop.isAccepted() && drop.dropAction() == Qt::CopyAction, "drop");
        settle(owner);
        check(shelf.items().size() == 2 && owner.ids().size() == 2, "two received");
        check(shelf.items().first().kind == "wechat" && read(shelf.items().first().path) == read(first),
              "chat bytes");
        check(shelf.items().at(1).kind == "wechat" && read(shelf.items()[1].path) == read(second),
              "second bytes");
        runLoop(480);
        auto *shown = edge.visibleFiles();
        check(shown && shown->count() == 2 && shown->item(0)->data(Qt::DecorationRole).isValid() &&
                  shown->item(1)->data(Qt::DecorationRole).isValid(),
              "thumbnails in collapsed-main mode");
        picture("panel-received");
        runLoop(1340);
        check(!edge.isExpanded() && HWND(edge.winId()) == hwnd, "receipt folds without window churn");
        std::cout << "PASS Shell IDataObject, cancel, release, two WeChat-pattern paths, timer\n" << std::flush;
        edge.expand(false);
        runLoop(180);
        bool canSupport = false;
        QTimer::singleShot(120, &edge, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!modal)
                return;
            auto *support = modal->findChild<QPushButton *>("supportLink");
            canSupport = edge.isExpanded() && support && support->isVisible() &&
                         support->toolTip() == "https://afdian.com/a/wszzhylcfyyy";
            if (app.arguments().size() >= 3)
                canSupport &= modal->grab().save(app.arguments()[2] + "/edge-support.png");
            modal->reject();
        });
        clickEdge(edge, "打赏");
        check(canSupport && edge.isExpanded() && !owner.isVisible(), "support without opening station");
        clickEdge(edge, "复制文件");
        Ref<IDataObject> obj;
        require(OleGetClipboard(&obj.ptr), "edge outgoing");
        checkFileObject(obj.ptr, shelf.paths(owner.ids()));
        clickEdge(edge, "移至历史");
        check(shelf.items().first().history && shelf.items()[1].history, "history");
        clickEdge(edge, "历史");
        clickEdge(edge, "全选");
        clickEdge(edge, "移回暂存");
        check(!shelf.items().first().history && !shelf.items().last().history, "restore");
        edge.showChat();
        auto *chat = static_cast<LocalBrowser *>(edge.findChild<QWidget *>("wechatBrowser"));
        check(chat && chat->directory().isEmpty(), "manual opt in");
        chat->connectFolder(QFileInfo(source).absolutePath());
        runLoop(400);
        auto *files = chat->findChild<QListWidget *>("localResults");
        check(files && files->count() == 2, "directory search");
        picture("panel-wechat");
        clickEdge(edge, "断开");
        check(chat->directory().isEmpty() && files->count() == 0, "disconnect");
        // The newer batch follows the pinned row in the panel, even though
        // the station is still in original insertion order.
        const auto a = shelf.items().at(0).id, b = shelf.items().at(1).id;
        const auto c = shelf.addFile(first, "batch-three", "wechat").id;
        shelf.mark({b}, Shelf::Pinned, true);
        owner.refresh();
        clickEdge(edge, "暂存");
        clickEdge(edge, "全选");
        check(shown->count() == 3 && shown->item(0)->data(Qt::UserRole) == b &&
                  shown->item(1)->data(Qt::UserRole) == c && shown->item(2)->data(Qt::UserRole) == a,
              "pinned then latest then oldest");
        clickEdge(edge, "复制文件");
        Ref<IDataObject> ordered;
        require(OleGetClipboard(&ordered.ptr), "ordered clipboard");
        checkFileObject(ordered.ptr, shelf.paths({b, c, a}));
        check(shelf.items().last().shared, "shared flag follows selected IDs");
        std::cout << "PASS pinned and mixed batches preserve visible order on Shell clipboard\n";
        edge.dock(EdgePanel::Left);
        check(edge.x() == edge.screen()->availableGeometry().x(), "snap left");
        edge.dock(EdgePanel::Top);
        check(edge.width() == 126 && edge.height() == 15 && edge.y() == edge.screen()->availableGeometry().y(),
              "snap top");
        edge.dock(EdgePanel::Right);
        const auto origin = edge.geometry().center();
        mouse(edge, QEvent::MouseButtonPress, origin);
        auto travel = edge.screen()->availableGeometry().topLeft() + QPoint(10, 188);
        mouse(edge, QEvent::MouseMove, travel);
        mouse(edge, QEvent::MouseButtonRelease, travel);
        check(edge.side() == EdgePanel::Left, "cross monitor midpoint");
        QSettings settings(owner.preferences(), QSettings::IniFormat);
        check(settings.value("edge/side").toInt() == int(EdgePanel::Left), "persistence");
        edge.dock(EdgePanel::Free);
        check(edge.isExpanded(), "free");
        edge.dock(EdgePanel::Right);
        edge.dismiss();
        check(!edge.isVisible(), "disable");
        check(read(first) == read(samples.filePath("试卷 01.png")), "original changed");
        app.clipboard()->clear();
        std::cout << "PASS copy out, archive/restore, explicit folder access, forget, positioning and close\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Edge FAIL " << e.what() << "\n";
        return 1;
    }
}
