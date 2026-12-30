// Interactive desktop test. It creates a private shelf and a real tray icon,
// sends events only to this process, and never reads the system clipboard.
#include "window.h"
#include <iostream>
namespace {
void check(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}
void pump(int ms = 100) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
QPushButton *button(QWidget *window, const QString &name) {
    for (auto *b : window->findChildren<QPushButton *>())
        if (b->text() == name && b->isVisible())
            return b;
    return nullptr;
}
QAction *command(QMenu *menu, const QString &name) {
    for (auto *a : menu->actions())
        if (a->text() == name)
            return a;
    throw std::runtime_error("missing tray action");
}
void checkFrame(Window &w) {
    const auto area = w.screen()->availableGeometry();
    auto frame = w.frameGeometry();
    // Windows can reserve a thin invisible resize border at the workarea edge.
    check(area.adjusted(-10, -10, 10, 10).contains(frame), "offscreen window");
    for (auto *b : w.findChildren<QPushButton *>())
        if (b->isVisibleTo(&w)) {
            check(w.rect().contains(QRect(b->mapTo(&w, QPoint()), b->size())), "clipped action");
            if (b->width() < b->sizeHint().width() - 2) {
                std::cerr << "width " << b->width() << "/" << b->sizeHint().width()
                          << " action=" << b->text().toUtf8().constData() << "\n";
                check(false, "button below preferred width");
            }
        }
}
void support(Window &w, QMenu *tray, int channels, const QString &dir) {
    bool shown = false, free = false, configured = false;
    QTimer::singleShot(90, &w, [&] {
        auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!modal)
            return;
        bool wechat = false, alipay = false, placeholder = false;
        for (auto *l : modal->findChildren<QLabel *>()) {
            free |= l->text().contains("所有功能永久免费");
            wechat |= l->text() == "微信";
            alipay |= l->text() == "支付宝";
            placeholder |= l->text().contains("未配置微信或支付宝");
        }
        configured = (channels == 0 && placeholder && !wechat && !alipay) ||
                     (channels == 1 && !placeholder && wechat && !alipay) ||
                     (channels == 2 && !placeholder && wechat && alipay);
        shown = modal->windowTitle() == "支持作者" && button(modal, "返回文件站");
        if (channels == 0 && !dir.isEmpty())
            shown &= modal->grab().save(dir + "/support.png");
        modal->accept();
    });
    if (tray)
        command(tray, "支持作者")->trigger();
    else {
        auto *b = button(&w, "打赏");
        check(b, "header support");
        b->click();
    }
    check(shown && free && configured, "support dialog configuration");
}
void testHotkey(Window &w, QMenu *menu, const QString &root, const QString &dir) {
    constexpr UINT mods = MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT;
    int vk = 0;
    for (int i = VK_F10; i >= VK_F1; --i) {
        if (RegisterHotKey(nullptr, 2317, mods, i)) {
            UnregisterHotKey(nullptr, 2317);
            vk = i;
            break;
        }
    }
    check(vk != 0, "no free test hotkey");
    const auto key = QKeySequence(QString("Ctrl+Alt+Shift+F%1").arg(vk - VK_F1 + 1));
    auto change = [&](bool clear) {
        bool found = false;
        QTimer::singleShot(80, &w, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!modal)
                return;
            auto *edit = modal->findChild<QKeySequenceEdit *>();
            auto *save = button(modal, "保存");
            auto *reset = button(modal, "清空");
            if (edit && save && reset) {
                if (clear)
                    reset->click();
                else
                    edit->setKeySequence(key);
                found = edit->keySequence() == (clear ? QKeySequence() : key);
                if (!clear && !dir.isEmpty())
                    found &= modal->grab().save(dir + "/shortcut.png");
                save->click();
            }
            if (modal->isVisible())
                modal->reject();
        });
        command(menu, "设置唤出快捷键")->trigger();
        check(found, "hotkey editor");
        QSettings saved(QDir(root).filePath("preferences.ini"), QSettings::IniFormat);
        check(saved.value("shortcut").toString() ==
                  (clear ? QString() : key.toString(QKeySequence::PortableText)),
              "hotkey persistence");
    };
    change(false);
    w.hide();
    pump();
    check(!RegisterHotKey(nullptr, 2317, mods, vk) && GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED,
          "registration not retained while hidden");
    check(PostMessageW(HWND(w.winId()), WM_HOTKEY, 42, MAKELPARAM(mods, vk)), "deliver own hotkey message");
    pump();
    check(w.isVisible() && !w.isMinimized(), "hotkey did not restore");
    change(true);
    check(RegisterHotKey(nullptr, 2317, mods, vk), "hotkey not released");
    UnregisterHotKey(nullptr, 2317);
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    prepareAppearance(app);
    try {
        check(app.platformName() == "windows" && QSystemTrayIcon::isSystemTrayAvailable(),
              "interactive shell required");
        const auto dir = app.arguments().value(1);
        const int channels = app.arguments().value(2).toInt();
        QTemporaryDir scratch;
        check(scratch.isValid(), "scratch");
        Shelf shelf(scratch.filePath("托盘 验收"));
        shelf.load();
        Window w(shelf, true);
        w.show();
        pump();
        std::cout << "DPR=" << w.devicePixelRatioF() << " window=" << w.width() << "x" << w.height()
                  << " workarea=" << w.screen()->availableGeometry().width() << "x"
                  << w.screen()->availableGeometry().height() << " channels=" << channels << std::endl;
        checkFrame(w);
        check(QApplication::activeModalWidget() == nullptr, "unexpected startup dialog");
        auto *tray = w.findChild<QSystemTrayIcon *>();
        check(tray && tray->isVisible() && tray->contextMenu(), "tray");
        auto *menu = tray->contextMenu();
        check(command(menu, "C 盘缓存清理") && command(menu, "设置 LibreOffice"), "tray actions");
        check(!w.close() && !w.isVisible() && tray->isVisible(), "hide to tray");
        command(menu, "打开YF box")->trigger();
        pump();
        check(w.isVisible(), "open from tray");
        command(menu, "置顶投递条")->trigger();
        pump();
        check(w.isVisible() && w.height() < 90 &&
                  (GetWindowLongPtrW(HWND(w.winId()), GWL_EXSTYLE) & WS_EX_TOPMOST),
              "mini HWND not topmost");
        checkFrame(w);
        check(button(&w, "展开"), "expand button");
        button(&w, "展开")->click();
        pump();
        check(!(GetWindowLongPtrW(HWND(w.winId()), GWL_EXSTYLE) & WS_EX_TOPMOST),
              "normal window stayed topmost");
        QPushButton *pin = nullptr;
        for (auto *b : w.findChildren<QPushButton *>())
            if (b->toolTip() == "窗口置顶")
                pin = b;
        check(pin, "pin button");
        pin->click();
        pump();
        check(GetWindowLongPtrW(HWND(w.winId()), GWL_EXSTYLE) & WS_EX_TOPMOST, "pin");
        pin->click();
        pump();
        check(!(GetWindowLongPtrW(HWND(w.winId()), GWL_EXSTYLE) & WS_EX_TOPMOST), "unpin");
        checkFrame(w);
        const auto previousSize = w.size();
        w.resize(365, 390);
        pump();
        std::cout << "minimum layout " << w.width() << "x" << w.height() << std::endl;
        if (!dir.isEmpty())
            check(w.grab().save(dir + "/minimum.png"), "minimum layout capture");
        checkFrame(w);
        w.resize(previousSize);
        pump();
        support(w, nullptr, channels, dir);
        support(w, menu, channels, dir);
        if (!channels)
            testHotkey(w, menu, shelf.root(), dir);
        bool exitRequested = false;
        auto *quit = command(menu, "退出");
        QTimer::singleShot(50, &w, [&] {
            exitRequested = true;
            quit->trigger();
        });
        QTimer::singleShot(5000, &app, [&] { app.exit(7); });
        check(app.exec() == 0 && exitRequested, "tray exit");
        std::cout << "PASS: tray hide/open/exit, native topmost, both support entries, settings\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Desktop FAIL: " << e.what() << '\n';
        return 1;
    }
}
