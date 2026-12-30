#include "window.h"
#include "winfiles.h"
#ifdef Q_OS_WIN

bool Window::nativeEvent(const QByteArray &type, void *message, qintptr *result) {
    const auto *msg = static_cast<MSG *>(message);
    if ((msg->message == WM_HOTKEY && msg->wParam == 42) || msg->message == WM_APP + 117) {
        QTimer::singleShot(0, this, [this] {
            if (auto *modal = QApplication::activeModalWidget()) {
                modal->raise();
                modal->activateWindow();
            } else if (!dragging)
                reveal();
        });
        *result = 0;
        return true;
    }
    return QWidget::nativeEvent(type, message, result);
}

bool Window::registerShortcut(const QKeySequence &sequence) {
    if (sequence.isEmpty())
        return true;
    if (sequence.count() != 1 || !registeredWindow)
        return false;
    const auto combination = sequence[0];
    const auto mods = combination.keyboardModifiers();
    const auto key = combination.key();
    UINT vk = 0, flags = MOD_NOREPEAT;
    if (mods.testFlag(Qt::ControlModifier))
        flags |= MOD_CONTROL;
    if (mods.testFlag(Qt::AltModifier))
        flags |= MOD_ALT;
    if (mods.testFlag(Qt::ShiftModifier))
        flags |= MOD_SHIFT;
    if (!(flags & (MOD_CONTROL | MOD_ALT)) || mods.testFlag(Qt::MetaModifier))
        return false;
    if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9))
        vk = UINT(key);
    else if (key >= Qt::Key_F1 && key <= Qt::Key_F11)
        vk = VK_F1 + UINT(key - Qt::Key_F1);
    if (!vk)
        return false;
    return RegisterHotKey(registeredWindow, 42, flags, vk) != FALSE;
}

void Window::showEvent(QShowEvent *e) {
    ensureStation();
    QWidget::showEvent(e);
    registerNative();
}

void Window::registerNative() {
    if (QGuiApplication::platformName() != "windows")
        return;
    const auto current = reinterpret_cast<HWND>(winId());
    if (registeredWindow == current)
        return;
    if (registeredWindow && IsWindow(registeredWindow)) {
        UnregisterHotKey(registeredWindow, 42);
        RemovePropW(registeredWindow, L"YFBox.MainWindow");
    }
    registeredWindow = current;
    disconnect(screenTracking);
    screenTracking = connect(windowHandle(), &QWindow::screenChanged, this,
                             [this] { QTimer::singleShot(0, this, [this] { fitScreen(); }); });
    SetPropW(current, L"YFBox.MainWindow", reinterpret_cast<HANDLE>(quintptr(1)));
    if (!registerShortcut(globalSequence))
        feedback("唤出快捷键已被占用，请从托盘菜单重新设置。", "attention");
}

void Window::shortcutDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle("设置唤出快捷键");
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);
    layout->addWidget(labelOf("全局唤出YF box", "title"));
    layout->addWidget(
        labelOf("在其他窗口按此组合键，即可展开暂存区。\n使用 Ctrl 或 Alt 搭配字母、数字或 F1 至 F11。"));
    auto *editor = new QKeySequenceEdit(&dlg);
    editor->setMaximumSequenceLength(1);
    editor->setClearButtonEnabled(true);
    editor->setKeySequence(globalSequence);
    layout->addWidget(editor);
    auto *info = labelOf("默认关闭。清空组合键并保存即可关闭。", "hint");
    layout->addWidget(info);
    auto *buttons = new QHBoxLayout;
    auto *clear = actionButton("清空", {}, "flat");
    auto *cancel = actionButton("取消");
    auto *saveKey = actionButton("保存", {}, "primary");
    buttons->addWidget(clear);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(saveKey);
    layout->addLayout(buttons);
    connect(clear, &QPushButton::clicked, editor, &QKeySequenceEdit::clear);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(saveKey, &QPushButton::clicked, &dlg, [&] {
        const auto candidate = editor->keySequence();
        UnregisterHotKey(registeredWindow, 42);
        if (!registerShortcut(candidate)) {
            registerShortcut(globalSequence);
            info->setText("该组合键无效或已被占用，请换一个。");
            return;
        }
        QSettings settings(QDir(store.root()).filePath("preferences.ini"), QSettings::IniFormat);
        settings.setValue("shortcut", candidate.toString(QKeySequence::PortableText));
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            UnregisterHotKey(registeredWindow, 42);
            registerShortcut(globalSequence);
            info->setText("无法保存，请检查暂存目录权限。");
            return;
        }
        globalSequence = candidate;
        dlg.accept();
    });
    if (dlg.exec() == QDialog::Accepted)
        feedback(globalSequence.isEmpty() ? "已关闭全局快捷键。"
                                          : "可按 " + globalSequence.toString() + " 唤出YF box。",
                 "success");
}
#endif
