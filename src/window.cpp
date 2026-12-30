#include "window.h"
#include "convert.h"
#include "edge.h"
#include "studio.h"
#include "support.h"
#include "transfer.h"
#ifdef Q_OS_WIN
#include "cache_dialog.h"
#endif
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

namespace {
constexpr int minimumFullWidth = 678;
constexpr int minimumFullHeight = 480;
class EngineChoice final : public QComboBox {
  protected:
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        // Stylesheet-backed combo boxes lose the native arrow on some Qt
        // Windows themes. Draw a DPI-independent chevron in the reserved area.
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#46618B"), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPoint center(width() - 16, height() / 2);
        const QPoint points[]{center + QPoint(-4, -2), center + QPoint(0, 2), center + QPoint(4, -2)};
        painter.drawPolyline(points, 3);
    }
};
QString batchId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
QString errorText(const std::exception &e) {
    return QString::fromUtf8(e.what());
}
QHBoxLayout *row(QVBoxLayout *parent) {
    auto *r = new QHBoxLayout;
    r->setSpacing(6);
    parent->addLayout(r);
    return r;
}
QHBoxLayout *lineIn(QWidget *widget) {
    auto *line = new QHBoxLayout(widget);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(6);
    return line;
}
void addButton(QHBoxLayout *line, QPushButton *b, const std::function<void()> &fn, QString help = {}) {
    line->addWidget(b);
    if (!help.isEmpty()) {
        b->setToolTip(help);
        b->setAccessibleName(help);
    }
    QObject::connect(b, &QPushButton::clicked, b, fn);
}
bool confirm(QWidget *parent, QString title, QString text, QString accept) {
    QMessageBox d(QMessageBox::Question, title, {}, QMessageBox::NoButton, parent);
    d.setTextFormat(Qt::PlainText);
    d.setText(text);
    auto *yes = d.addButton(accept, QMessageBox::AcceptRole);
    auto *no = d.addButton("取消", QMessageBox::RejectRole);
    d.setDefaultButton(no);
    d.exec();
    return d.clickedButton() == yes;
}
} // namespace

Window::Window(Shelf &shelf, bool useTray, bool lazy) : store(shelf) {
    uptime.start();
    QSettings prefs(preferences(), QSettings::IniFormat);
    chatFolder = prefs.value("wechat/directory").toString();
    references = prefs.value("station/references", true).toBool();
    autoShots = prefs.value("station/autoShots", false).toBool();
    setupAutoShots();
#ifdef Q_OS_WIN
    if (prefs.value("wechat/assist", false).toBool())
        chatCapture.enable(true);
#endif
    waitTimer.setInterval(650);
    connect(&waitTimer, &QTimer::timeout, this, [this] { checkWaiting(); });
    setWindowTitle("YF box · Windows");
    setObjectName("surface");
    setAcceptDrops(true);
    setMinimumSize(minimumFullWidth, minimumFullHeight);
    resize(954, 706);
#ifdef Q_OS_WIN
    const QSettings settings(QDir(store.root()).filePath("preferences.ini"), QSettings::IniFormat);
    globalSequence =
        QKeySequence::fromString(settings.value("shortcut").toString(), QKeySequence::PortableText);
#endif
    retentionHours = prefs.value("station/retention", 0).toInt();
    expiryTimer.setInterval(10 * 60 * 1000);
    expiryTimer.setTimerType(Qt::VeryCoarseTimer);
    connect(&expiryTimer, &QTimer::timeout, this, [this] { expireCopies(); });
    if (retentionHours) {
        expiryTimer.start();
        QTimer::singleShot(5000, this, [this] { expireCopies(); });
    }
    thumbTimer.setSingleShot(true);
    thumbTimer.setInterval(55);
    rows = store.items();
    if (useTray && QSystemTrayIcon::isSystemTrayAvailable()) {
        tray = new QSystemTrayIcon(windowIcon(), this);
        auto *menu = new QMenu(this);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            for (auto *item : menu->actions())
                item->setEnabled(!QApplication::activeModalWidget() && !dragging &&
                                 (!busy || item->text() == "打开YF box" || item->text() == "置顶投递条"));
        });
        menu->addAction("打开YF box", this, [this] { reveal(); });
        auto *edgeMenu = menu->addMenu("贴边接收条");
        connect(edgeMenu, &QMenu::aboutToShow, this, [this, edgeMenu] {
            edgeMenu->clear();
            ensureEdge();
            edge->addMenu(edgeMenu);
        });
        menu->addAction("微信已下载文件", this, [this] {
            showEdge(true);
            edge->showChat();
        });
        menu->addAction("待接收的附件", this, [this] { showWaiting(); });
        menu->addAction("置顶投递条", this, [this] {
            reveal();
            setMini(true);
        });
        menu->addAction("粘贴截图或文件", this, [this] {
            reveal();
            if (!busy)
                receive(QApplication::clipboard()->mimeData());
        });
        menu->addSeparator();
#ifdef Q_OS_WIN
        menu->addAction("设置唤出快捷键", this, [this] {
            if (!busy && !dragging) {
                reveal();
                shortcutDialog();
            }
        });
        menu->addAction("C 盘缓存清理", this, [this] {
            if (!busy) {
                reveal();
                showCacheDialog(this);
            }
        });
        menu->addAction("设置 LibreOffice", this, [this] {
            if (!busy) {
                reveal();
                chooseLibreOffice();
            }
        });
#endif
        menu->addAction("设置", this, [this] {
            reveal();
            editSettings();
        });
        menu->addAction("支持作者", this, [this] {
            reveal();
            Support::show(this);
        });
        menu->addSeparator();
        menu->addAction("退出", this, [this] {
            if (closeAllowed())
                qApp->exit(0);
        });
        tray->setContextMenu(menu);
        tray->setToolTip("YF box · 单击打开");
        connect(tray, &QSystemTrayIcon::activated, this, [this](auto why) {
            if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick) {
                if (auto *modal = QApplication::activeModalWidget()) {
                    modal->raise();
                    modal->activateWindow();
                } else if (!dragging)
                    reveal();
            }
        });
        tray->show();
    }
    if (!lazy || !tray)
        ensureStation();
}
void Window::ensureStation() {
    if (list)
        return;
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    full = new QWidget;
    // The station becomes page zero of Studio once its controls exist.
    auto *box = new QVBoxLayout(full);
    box->setContentsMargins(21, 18, 21, 14);
    box->setSpacing(11);
    auto *header = row(box);
    header->setSpacing(5);
    header->addWidget(labelOf("文件站", "pageTitle"));
    header->addStretch();
    addButton(
        header, actionButton("微信文件", "chat", "flat"), [this] { openBrowser(true); },
        "选择已下载的微信附件");
    addButton(
        header, actionButton("文件夹", "folder", "flat"), [this] { openBrowser(false); }, "浏览本机文件夹");
    addButton(
        header, actionButton("贴边条", "edge", "flat"), [this] { showEdge(true); }, "展开贴边接收条  Ctrl+0");
    pin = actionButton("", "pin", "flat");
    pin->setCheckable(true);
    addButton(
        header, pin,
        [this] {
            const auto position = frameGeometry().topLeft();
            setWindowFlag(Qt::WindowStaysOnTopHint, pin->isChecked());
            show();
            move(position);
            fitScreen();
            pin->setToolTip(pin->isChecked() ? "取消置顶" : "窗口置顶");
        },
        "窗口置顶");
    addButton(header, actionButton("小窗", "mini", "flat"), [this] { setMini(true); }, "切换到置顶投递条");

    dropArea = new DropPanel;
    dropArea->setObjectName("drop");
    dropArea->setMinimumHeight(104);
    dropArea->setCursor(Qt::PointingHandCursor);
    dropArea->installEventFilter(this);
    dropArea->setAccessibleName("点击添加文件，也可拖放或粘贴");
    auto *dropLayout = new QHBoxLayout(dropArea);
    dropLayout->setSpacing(14);
    dropLayout->setContentsMargins(12, 8, 12, 8);
    dropLayout->addStretch();
    art = new QLabel;
    art->setPixmap(dropIllustration(80));
    dropLayout->addWidget(art);
    auto *words = new QVBoxLayout;
    words->setAlignment(Qt::AlignVCenter);
    words->setSpacing(5);
    dropTitle = labelOf("拖文件到这里，或点击添加", "dropTitle");
    dropText = labelOf("Ctrl+V 粘贴截图或文件  ·  原件留在原处", "hint");
    words->addWidget(dropTitle);
    words->addWidget(dropText);
    dropLayout->addLayout(words);
    dropLayout->addStretch();
    box->addWidget(dropArea);
    pendingButton = actionButton("待确认的附件", {}, "accent");
    pendingButton->hide();
    box->addWidget(pendingButton);
    connect(pendingButton, &QPushButton::clicked, this, [this] { showWaiting(); });

    toolsLine = new QWidget;
    auto *tools = lineIn(toolsLine);
    box->addWidget(toolsLine);
    title = labelOf("暂存", "title");
    usage = labelOf("");
    tools->addWidget(title);
    tools->addWidget(usage);
    tools->addStretch();
    up = actionButton("", "up", "flat");
    down = actionButton("", "down", "flat");
    all = actionButton("全选", {}, "link");
    sort = actionButton("排序", "natural", "flat");
    addButton(tools, sort, [this] { naturalOrder(); }, "按文件名自然排序，例如第 2 页排在第 10 页前");
    addButton(tools, up, [this] { moveBy(-1); }, "上移所选项");
    addButton(tools, down, [this] { moveBy(1); }, "下移所选项");
    addButton(tools, all, [this] {
        auto visible = visibleIds();
        select(ids().size() == visible.size() ? QStringList{} : visible);
    });
    list = new FileList(this);
    list->setMinimumHeight(68);
    list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    list->setAccessibleName("暂存文件");
    list->dragOut = [this] { sendOut(true); };
    connect(list, &QListWidget::itemSelectionChanged, this, [this] {
        actions();
        if (!busy)
            feedback("按列表顺序处理。双击预览，勾选多项一起拖走。");
    });
    connect(list, &QListWidget::itemDoubleClicked, this, [this] { preview(); });
    empty = new QWidget;
    auto *welcome = new QVBoxLayout(empty);
    welcome->setAlignment(Qt::AlignVCenter);
    welcome->setContentsMargins(0, 6, 0, 10);
    welcome->setSpacing(13);
    auto *hero = new QLabel;
    hero->setPixmap(dropIllustration(128));
    hero->setAlignment(Qt::AlignCenter);
    welcome->addWidget(hero);
    auto *heading = labelOf("收在一起，排好再带走", "emptyHeading");
    heading->setAlignment(Qt::AlignCenter);
    welcome->addWidget(heading);
    auto *intro = labelOf("分次拖入照片、文档或截图，转换结果会自动回到这里。", "emptyDetail");
    intro->setAlignment(Qt::AlignCenter);
    intro->setWordWrap(true);
    welcome->addWidget(intro);
    welcome->addSpacing(7);
    auto *quick = row(welcome);
    quick->addStretch();
    addButton(
        quick, actionButton("粘贴截图", "paste", "quick"),
        [this] { receive(QApplication::clipboard()->mimeData()); }, "粘贴剪贴板中的截图或文件");
    addButton(
        quick, actionButton("图片转 PDF", "photo", "quick"), [this] { pick("pdf"); },
        "添加图片，按列表顺序合成 PDF");
    addButton(
        quick, actionButton("文档转 PDF", "doc", "quick"), [this] { pick("office"); },
        "添加 DOCX、XLSX 或 PPTX 并选择本机转换引擎");
    quick->addStretch();
    box->addWidget(empty, 1);
    box->addWidget(list, 1);
    auto *rule = new QFrame;
    rule->setObjectName("rule");
    rule->setFixedHeight(1);
    box->addWidget(rule);
    transferLine = new QWidget;
    auto *convert = lineIn(transferLine);
    box->addWidget(transferLine);
    count = labelOf("", "captionStrong");
    convert->addWidget(count);
    convert->addStretch();
    suggestion = labelOf("", "hint");
    convert->addWidget(suggestion);
    pdf = actionButton("合成 PDF", {}, "accent");
    jpg = actionButton("转 JPG");
    png = actionButton("转 PNG");
    office = actionButton("文档转 PDF", {}, "accent");
    engine = actionButton("设置引擎", {}, "link");
    edit = actionButton({}, "edit", "flat");
    addButton(convert, pdf, [this] { transform("pdf"); }, "按列表顺序生成 A4 PDF，每图一页");
    addButton(convert, edit, [this] { namePdf(); }, "指定 PDF 名称再合成");
    addButton(convert, jpg, [this] { transform("jpg"); });
    addButton(convert, png, [this] { transform("png"); });
    addButton(convert, engine, [this] { chooseLibreOffice(); }, "指定本机 LibreOffice 程序");
    addButton(convert, office, [this] { transform("office"); });
    transferLine->setMinimumHeight(pdf->sizeHint().height());
    footerLine = new QWidget;
    auto *footer = lineIn(footerLine);
    box->addWidget(footerLine);
    remove = actionButton("清理", "bin", "flat");
    save = actionButton("另存副本", "folder");
    copy = actionButton("复制文件", "copy", "primary");
    addButton(footer, remove, [this] { trash(); }, "将选中的站内副本移至系统回收站");
    footer->addStretch();
    copyImage = actionButton("复制图片", "photo", "flat");
    addButton(
        footer, copyImage, [this] { copyPixels(); }, "复制图片内容，可直接粘贴到微信或文档  Ctrl+Shift+C");
    addButton(footer, save, [this] { exportTo(); });
    addButton(footer, copy, [this] { sendOut(false); }, "复制所选文件，去目标窗口粘贴");
    copy->setMinimumWidth(120);
    progress = new QProgressBar;
    progress->setTextVisible(false);
    progress->hide();
    box->addWidget(progress);
    status = labelOf("普通文件默认引用原件，微信附件和截图保留副本。", "hint");
    status->setMinimumWidth(0);
    status->setWordWrap(true);
    status->setMinimumHeight(20);
    box->addWidget(status);

    studio = new Studio(*this, full);
    outer->addWidget(studio);
    mini = new QFrame;
    mini->setObjectName("mini");
    outer->addWidget(mini);
    mini->hide();
    mini->installEventFilter(this);
    auto *bar = new QHBoxLayout(mini);
    bar->setContentsMargins(12, 6, 10, 6);
    bar->setSpacing(8);
    auto *small = new QLabel;
    small->setPixmap(glyph("logo").pixmap(27, 27));
    bar->addWidget(small);
    miniCount = labelOf("", "captionStrong");
    bar->addWidget(miniCount, 1);
    mini->setToolTip("拖动空白处移动小窗 · Ctrl+V 粘贴 · 双击展开");
    addButton(bar, actionButton("展开", {}, "link"), [this] { setMini(false); });
    auto shortcut = [this](const QKeySequence &key, const std::function<void()> &fn) {
        auto *s = new QShortcut(key, this);
        connect(s, &QShortcut::activated, this, fn);
    };
    shortcut(QKeySequence::Copy, [this] {
        if (studio->onStation())
            sendOut(false);
    });
    shortcut(QKeySequence("Ctrl+Shift+C"), [this] {
        if (studio->onStation())
            copyPixels();
    });
    shortcut(QKeySequence::Paste, [this] {
        if (!busy && !dragging)
            receive(QApplication::clipboard()->mimeData());
    });
    shortcut(QKeySequence::Open, [this] {
        if (!busy && !dragging)
            pick();
    });
    shortcut(QKeySequence(Qt::Key_Space), [this] {
        if (!compact && studio->onStation())
            preview();
    });
    shortcut(QKeySequence::Delete, [this] {
        if (!compact && studio->onStation())
            trash();
    });
    shortcut(QKeySequence(Qt::Key_Escape), [this] {
        if (compact)
            setMini(false);
        else if (!busy && !dragging)
            list->clearSelection();
    });
    shortcut(QKeySequence("Alt+Up"), [this] {
        if (!compact && studio->onStation())
            moveBy(-1);
    });
    shortcut(QKeySequence("Alt+Down"), [this] {
        if (!compact && studio->onStation())
            moveBy(1);
    });
    shortcut(QKeySequence("Ctrl+W"), [this] { close(); });
    shortcut(QKeySequence("Ctrl+Q"), [this] {
        if (closeAllowed())
            qApp->exit(0);
    });
    shortcut(QKeySequence("Ctrl+M"), [this] {
        if (!dragging)
            setMini(!compact);
    });
    shortcut(QKeySequence("Ctrl+S"), [this] {
        if (!compact && studio->onStation())
            exportTo();
    });
    shortcut(QKeySequence("Ctrl+0"), [this] {
        if (!dragging) {
            ensureEdge();
            edge->toggle();
        }
    });
    for (int k = 1; k <= 6; ++k)
        shortcut(QKeySequence("Ctrl+" + QString::number(k)), [this, k] {
            if (!dragging)
                openPage(k - 1);
        });
    connect(&worker, &QFutureWatcher<Result>::finished, this, [this] {
        // Move the decoded bitmap out of the future. Only the clipboard should
        // own it after this slot returns.
        auto r = worker.future().takeResult();
        busy = false;
        const bool returnToFiles = processing && r.errors.isEmpty() && !r.selected.isEmpty();
        processing = false;
        cancelTask.reset();
        full->setEnabled(true);
        studio->taskState();
        progress->hide();
        if (!r.pixels.isNull()) {
            miniCount->setText(QString("拖入暂存  ·  %1").arg(rows.size()));
#ifdef Q_OS_WIN
            if (QGuiApplication::platformName() == "windows" &&
                r.clipboardSequence != GetClipboardSequenceNumber()) {
                feedback("剪贴板已更新，未覆盖新内容。需要时请再次复制图片。", "attention");
                return;
            }
#endif
            auto *clip = QApplication::clipboard();
            clip->setImage(r.pixels);
            if (!clip->ownsClipboard() && QGuiApplication::platformName() == "windows")
                feedback("剪贴板正被其他应用占用，请重试。", "attention");
            else
                feedback("已复制图片内容。请到聊天输入框或文档中粘贴。", "success");
            return;
        }
        if (returnToFiles)
            studio->open(0);
        refresh(r.selected);
        feedback(r.message, r.errors.isEmpty() ? "success" : "attention");
        if (edge && r.followUp.isEmpty())
            edge->received(r.errors.isEmpty());
        if (!r.errors.isEmpty()) {
            reveal();
            warn(r.message + "\n" + r.errors.mid(0, 5).join("\n") +
                 (r.errors.size() > 5 ? "\n其余失败项未列出。" : ""));
        } else if (!r.followUp.isEmpty() && !r.selected.isEmpty()) {
            transform(r.followUp);
        }
    });
    connect(&thumbTimer, &QTimer::timeout, this, [this] { loadThumbnail(); });
    connect(list->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { thumbTimer.start(); });
    connect(&thumbnails, &QFutureWatcher<QImage>::finished, this, [this] {
        const auto image = thumbnails.future().takeResult();
        if (!image.isNull())
            thumbImages.insert(thumbId, image);
        thumbId.clear();
        thumbTimer.start();
    });
    refresh();
    QTimer::singleShot(0, this, [this] { fitScreen(); });
}
Window::~Window() {
#ifdef Q_OS_WIN
    chatCapture.enable(false);
    if (downloadHelper) {
        downloadHelper->disconnect(this);
        downloadHelper->kill();
        downloadHelper->waitForFinished(1500);
    }
    if (registeredWindow && IsWindow(registeredWindow)) {
        UnregisterHotKey(registeredWindow, 42);
        RemovePropW(registeredWindow, L"YFBox.MainWindow");
    }
#endif
    delete edge;
    edge = nullptr;
    worker.waitForFinished();
    thumbnails.waitForFinished();
}
void Window::warn(const QString &text) {
    QMessageBox d(QMessageBox::Warning, "YF box", {}, QMessageBox::NoButton, this);
    d.setTextFormat(Qt::PlainText);
    d.setText(text);
    d.addButton("知道了", QMessageBox::AcceptRole);
    d.exec();
}
void Window::feedback(const QString &text, const QString &tone) {
    if (!list) {
        if (edge)
            edge->message(text, tone);
        if (tray && tone == "attention")
            tray->setToolTip("YF box · " + text);
        return;
    }
    if (studio)
        studio->reflect(text, tone);
    if (edge)
        edge->message(text, tone);
    status->setObjectName(tone);
    status->setText(text);
    status->style()->unpolish(status);
    status->style()->polish(status);
    status->setAccessibleDescription(text);
}
void Window::fitScreen() {
    auto *target = QGuiApplication::screenAt(frameGeometry().center());
    if (!target)
        target = screen();
    if (!target || isMaximized() || isMinimized())
        return;
    const auto area = target->availableGeometry();
    const auto border = frameGeometry().size() - size();
    const QSize maximum(qMax(1, area.width() - border.width() - 8),
                        qMax(1, area.height() - border.height() - 8));
    if (size().width() > maximum.width() || size().height() > maximum.height())
        resize(size().boundedTo(maximum));
    const auto frame = frameGeometry();
    const auto x = qBound(area.left(), frame.left(), qMax(area.left(), area.right() - frame.width() + 1));
    const auto y = qBound(area.top(), frame.top(), qMax(area.top(), area.bottom() - frame.height() + 1));
    if (QPoint(x, y) != frame.topLeft())
        move(x, y);
}
void Window::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (compact) {
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()), 12, 12);
        setMask(QRegion(path.toFillPolygon().toPolygon()));
    } else if (list && shortWindow != (height() < 545)) {
        shortWindow = height() < 545;
        dropArea->setMinimumHeight(shortWindow ? 68 : 104);
        full->layout()->setSpacing(shortWindow ? 8 : 11);
        art->setPixmap(shortWindow || rows.isEmpty() ? glyph("drop", "#2C5DDB").pixmap(34, 34)
                                                     : dropIllustration(78));
    }
    if (studio && !compact)
        studio->adjust();
    if (list) {
        thumbTimer.start();
        if (!compact && event->oldSize().height() > height()) {
            QTimer::singleShot(0, this, [this] {
                if (auto *item = list->currentItem(); item && item->isSelected() && list->isVisible())
                    list->scrollToItem(item, QAbstractItemView::EnsureVisible);
            });
        }
    }
}
void Window::setMini(bool enabled) {
    ensureStation();
    if (compact == enabled || dragging)
        return;
    if (enabled) {
        normalSize = size();
        normalPosition = frameGeometry().topLeft();
    }
    const auto oldPosition = frameGeometry().topLeft();
    compact = enabled;
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    studio->setVisible(!compact);
    mini->setVisible(compact);
    auto flags = windowFlags();
    flags.setFlag(Qt::WindowStaysOnTopHint, compact || pin->isChecked());
    flags.setFlag(Qt::FramelessWindowHint, compact);
    setWindowFlags(flags);
    layout()->activate();
    if (compact) {
        releaseThumbnails();
        setFixedSize(236, 54);
        move(oldPosition);
    } else {
        clearMask();
        setMinimumSize(minimumFullWidth, minimumFullHeight);
        resize(normalSize);
        const auto *screenThen = QGuiApplication::screenAt(normalPosition);
        const auto *screenNow = QGuiApplication::screenAt(oldPosition);
        move(screenNow && screenNow != screenThen ? oldPosition : normalPosition);
        thumbTimer.start();
    }
    showNormal();
    fitScreen();
}
void Window::reveal() {
    setMini(false);
    showNormal();
    fitScreen();
    raise();
    activateWindow();
    thumbTimer.start();
}
bool Window::closeAllowed() {
    if (QApplication::activeModalWidget()) {
        QApplication::activeModalWidget()->raise();
        return false;
    }
    if (busy || dragging) {
        reveal();
        feedback("请等待当前操作结束再退出。");
        return false;
    }
    return true;
}
void Window::closeEvent(QCloseEvent *e) {
    if (tray && tray->isVisible() && QSystemTrayIcon::isSystemTrayAvailable()) {
        hide();
        releaseThumbnails();
        e->ignore();
    } else if (closeAllowed())
        e->accept();
    else
        e->ignore();
}
void Window::pick(const QString &operation) {
    if (busy || dragging)
        return;
    const auto filter =
        operation == "pdf" ? "图片 (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.gif *.webp)"
        : operation == "office"
            ? "办公文档 (*.docx *.xlsx *.pptx *.doc *.xls *.ppt *.odt *.ods *.odp *.rtf *.wps *.et *.dps)"
            : "所有文件 (*)";
    addFiles(QFileDialog::getOpenFileNames(this, "添加文件", {}, filter), operation);
}
bool Window::eventFilter(QObject *o, QEvent *e) {
    if (o == dropArea && e->type() == QEvent::MouseButtonRelease && !busy && !dragging &&
        static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton &&
        dropArea->rect().contains(static_cast<QMouseEvent *>(e)->position().toPoint())) {
        pick();
        return true;
    }
    if (o == mini) {
        if (e->type() == QEvent::MouseButtonDblClick) {
            setMini(false);
            return true;
        }
        if (e->type() == QEvent::MouseButtonPress &&
            static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton && windowHandle())
            return windowHandle()->startSystemMove();
    }
    return QWidget::eventFilter(o, e);
}
void Window::highlight(bool on) {
    dropArea->setProperty("active", on);
    dropArea->update();
    mini->setProperty("active", on);
    mini->style()->unpolish(mini);
    mini->style()->polish(mini);
    mini->update();
    dropTitle->setText(on ? "松开鼠标，加入暂存" : "拖文件到这里，或点击添加");
    dropText->setText(on ? "按拖入顺序收取，原件留在原处" : "Ctrl+V 粘贴截图或文件  ·  原件留在原处");
    if (!busy)
        miniCount->setText(on ? "松开即可暂存" : QString("拖入暂存  ·  %1").arg(rows.size()));
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if (busy || dragging || QApplication::activeModalWidget()) {
        e->ignore();
        return;
    }
    if (!(e->possibleActions() & Qt::CopyAction) ||
        Transfer::classify(e->mimeData()) == Transfer::Content::Unavailable) {
        feedback(Transfer::help(), "attention");
        if (compact) {
            miniCount->setText("请先另存到本地");
            QTimer::singleShot(3500, this, [this] {
                if (!busy)
                    highlight(false);
            });
        }
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
    highlight(true);
}
void Window::dragMoveEvent(QDragMoveEvent *e) {
    if (!busy && !dragging && (e->possibleActions() & Qt::CopyAction)) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    } else
        e->ignore();
}
void Window::dragLeaveEvent(QDragLeaveEvent *) {
    highlight(false);
}
void Window::dropEvent(QDropEvent *e) {
    highlight(false);
    if (busy || dragging || !(e->possibleActions() & Qt::CopyAction) || !receive(e->mimeData(), true)) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

QStringList Window::ids(bool selectedOnly) const {
    if (!list)
        return {};
    QStringList result;
    for (int i = 0; i < list->count(); ++i) {
        auto *entry = list->item(i);
        if (!selectedOnly || entry->isSelected())
            result << entry->data(Qt::UserRole).toString();
    }
    return result;
}
void Window::refresh(const QStringList &selection) {
    if (!list) {
        ensureStation();
        if (selection.isEmpty())
            return;
    }
    QSignalBlocker block(list);
    const auto scroll = list->verticalScrollBar()->value();
    releaseThumbnails();
    list->clear();
    rows = store.items();
    qint64 sum = 0;
    QHash<QString, int> groups;
    const QSet<QString> selected(selection.begin(), selection.end());
    QListWidgetItem *first = nullptr;
    for (const auto &it : rows) {
        if (!groups.contains(it.batch))
            groups.insert(it.batch, int(groups.size() + 1));
        QString kind = it.kind == "shot"     ? "截图"
                       : it.kind == "result" ? "转换结果"
                       : it.kind == "wechat" ? "微信副本"
                       : it.kind == "stream" ? "附件副本"
                       : it.kind == "bitmap" ? "图片 · 需核对"
                       : it.reference()      ? "原件引用"
                                             : "暂存副本";
        if (!it.reference() && !QFileInfo::exists(it.path))
            kind = "副本缺失";
        if (it.history)
            kind.prepend("历史 · ");
        if (it.starred)
            kind.prepend("★ ");
        if (it.pinned)
            kind.prepend("固定 · ");
        const QString desc =
            QString("%1   ·   %2   ·   第 %3 组").arg(kind, prettySize(it.bytes)).arg(groups.value(it.batch));
        auto *item = new QListWidgetItem(QFileInfo(it.path).fileName(), list);
        item->setData(Qt::UserRole, it.id);
        item->setData(Qt::UserRole + 1, desc);
        item->setData(Qt::UserRole + 2, it.kind);
        item->setData(Qt::UserRole + 4, list->count() - 1);
        item->setData(Qt::AccessibleTextRole, item->text() + " " + desc);
        item->setToolTip(Qt::convertFromPlainText(QDir::toNativeSeparators(it.path) + "\n" + desc));
        if (selected.contains(it.id)) {
            item->setSelected(true);
            if (!first)
                first = item;
        }
        if (it.bytes <= std::numeric_limits<qint64>::max() - sum)
            sum += it.bytes;
    }
    title->setText(QString("暂存  %1").arg(rows.size()));
    usage->setText("  " + prettySize(sum));
    miniCount->setText(QString("拖入暂存  ·  %1").arg(rows.size()));
    const bool isEmpty = rows.isEmpty();
    empty->setVisible(isEmpty);
    for (auto *element : {toolsLine, footerLine, transferLine, static_cast<QWidget *>(list)})
        element->setVisible(!isEmpty);
    art->setPixmap(shortWindow || isEmpty ? glyph("drop", "#2C5DDB").pixmap(34, 34) : dropIllustration(78));
    if (first) {
        list->setCurrentItem(first, QItemSelectionModel::NoUpdate);
        list->scrollToItem(first, selected.size() > 1 ? QAbstractItemView::PositionAtTop
                                                      : QAbstractItemView::EnsureVisible);
    } else
        list->verticalScrollBar()->setValue(scroll);
    if (studio) {
        studio->filterForSelected();
        if (routeIndex == 3)
            studio->listCopies();
    }
    actions();
    thumbTried.clear();
    thumbTimer.start();
    if (edge)
        edge->refresh();
}
void Window::releaseThumbnails() {
    thumbTimer.stop();
    for (const auto &index : std::as_const(thumbRows))
        if (index.isValid())
            const_cast<QAbstractItemModel *>(index.model())->setData(index, QVariant(), Qt::DecorationRole);
    thumbRows.clear();
    thumbImages.clear();
    thumbTried.clear();
    if (edge && edge->visibleFiles())
        thumbTimer.start();
}
void Window::loadThumbnail() {
    if (busy || !thumbId.isEmpty())
        return;
    // Both lists use a uniform row height. Resolve only visible items, including
    // discontiguous results from search. Never keep a decoded offscreen image.
    QList<QPersistentModelIndex> visible;
    QSet<QString> requested;
    auto collect = [&](FileList *view) {
        if (!view || !view->isVisible() || !view->count())
            return;
        for (int y = 1; y < view->viewport()->height();) {
            auto index = view->indexAt(QPoint(5, y));
            if (!index.isValid())
                break;
            const int i = index.data(Qt::UserRole + 4).toInt();
            if (i >= 0 && i < rows.size() && rows.at(i).id == index.data(Qt::UserRole).toString() &&
                rows.at(i).bytes <= 12 * 1024 * 1024 && Convert::isImage(rows.at(i).path)) {
                requested.insert(rows.at(i).id);
                visible.append(index);
            }
            y = qMax(y + 1, view->visualRect(index).bottom() + 1);
        }
    };
    if (edge)
        collect(edge->visibleFiles());
    if (!compact)
        collect(list);
    for (const auto &i : std::as_const(thumbRows))
        if (i.isValid() && !visible.contains(i))
            const_cast<QAbstractItemModel *>(i.model())->setData(i, QVariant(), Qt::DecorationRole);
    thumbRows = visible;
    thumbTried.intersect(requested);
    for (auto it = thumbImages.begin(); it != thumbImages.end();)
        if (!requested.contains(it.key()))
            it = thumbImages.erase(it);
        else
            ++it;
    for (const auto &i : std::as_const(visible)) {
        const auto id = i.data(Qt::UserRole).toString();
        if (thumbImages.contains(id)) {
            if (!i.data(Qt::DecorationRole).isValid())
                const_cast<QAbstractItemModel *>(i.model())->setData(i, thumbImages.value(id),
                                                                     Qt::DecorationRole);
            continue;
        }
        if (thumbTried.contains(id))
            continue;
        thumbTried.insert(id);
        QString path;
        try {
            path = store.paths({id}).first();
        } catch (...) {
            continue;
        }
        thumbId = id;
        thumbnails.setFuture(QtConcurrent::run([path] {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const auto sz = reader.size();
            const auto fmt = reader.format().toLower();
            if (sz.isEmpty() || sz.width() > 12000 || sz.height() > 12000 ||
                qint64(sz.width()) * sz.height() > 6000000 || !Convert::allowedImageFormat(fmt))
                return QImage{};
            reader.setScaledSize(sz.scaled(QSize(96, 96), Qt::KeepAspectRatio));
            return reader.read();
        }));
        return;
    }
}
void Window::actions() {
    int n = 0;
    bool images = true, docs = true;
    QStringList documents;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->isSelected()) {
            n++;
            images &= Convert::isImage(rows[i].path);
            docs &= Convert::isOffice(rows[i].path);
            if (docs)
                documents << rows[i].path;
        }
    count->setText(n ? QString("已选 %1 项").arg(n) : "尚未选择");
    const auto visible = visibleIds();
    all->setText(n && n == visible.size() ? "取消全选" : "全选");
    all->setEnabled(!visible.isEmpty());
    sort->setEnabled(visible.size() > 1);
    for (auto *b : {remove, save, copy})
        b->setEnabled(n > 0);
    copyImage->setVisible(n == 1 && images);
    for (auto *b : {pdf, jpg, png, edit})
        b->setVisible(n && images);
    pdf->setText(n > 1 ? "合成 PDF" : "转 PDF");
    office->setVisible(n && docs);
#ifdef Q_OS_WIN
    engine->setVisible(n && docs);
#else
    engine->hide();
#endif
    if (n && docs) {
        bool ready = !Convert::officePath().isEmpty();
        if (!ready) {
            ready = true;
            QSet<QString> types;
            for (const auto &path : documents) {
                const auto ext = QFileInfo(path).suffix().toLower();
                if (!types.contains(ext)) {
                    types.insert(ext);
                    ready &= Convert::hasNativeOffice(path);
                }
            }
        }
        office->setEnabled(ready);
        suggestion->setText(ready ? "" : "需 LibreOffice");
    } else
        suggestion->setText(!n ? "选中图片或文档可转换格式" : images ? "" : "可整组拖出");
    const auto selected = ids();
    up->setEnabled(n && !visible.isEmpty() && !selected.contains(visible.first()));
    down->setEnabled(n && !visible.isEmpty() && !selected.contains(visible.last()));
    if (studio)
        studio->updateSelection();
}
QStringList Window::visibleIds() const {
    QStringList visible;
    for (int i = 0; i < list->count(); ++i)
        if (!list->isRowHidden(i))
            visible.append(list->item(i)->data(Qt::UserRole).toString());
    return visible;
}
void Window::moveBy(int delta) {
    if (busy || dragging)
        return;
    auto order = visibleIds(), selected = ids();
    if (order.size() < 2 || selected.isEmpty() || selected.contains(delta < 0 ? order.first() : order.last()))
        return;
    const QSet<QString> group(selected.begin(), selected.end());
    for (int i = 0; i < order.size(); ++i) {
        const int p = delta < 0 ? i : int(order.size()) - i - 1;
        if (group.contains(order[p]))
            order.swapItemsAt(p, p + delta);
    }
    try {
        auto complete = ids(false);
        int k = 0;
        for (int i = 0; i < complete.size(); ++i)
            if (!list->isRowHidden(i))
                complete[i] = order[k++];
        store.reorder(complete);
        refresh(selected);
        feedback("已保存顺序，合成 PDF 时从上到下排页。", "success");
    } catch (const std::exception &e) {
        warn(errorText(e));
    }
}
void Window::naturalOrder() {
    if (busy || dragging || rows.size() < 2)
        return;
    const auto selected = ids();
    const QSet<QString> marked(selected.begin(), selected.end());
    QList<Item> sortable;
    auto result = ids(false);
    QList<int> slotsToSort;
    for (int i = 0; i < rows.size(); ++i)
        if (!list->isRowHidden(i) && (selected.size() < 2 || marked.contains(rows[i].id))) {
            slotsToSort << i;
            sortable << rows[i];
        }
    QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(sortable.begin(), sortable.end(), [&](const auto &a, const auto &b) {
        return collator.compare(QFileInfo(a.path).fileName(), QFileInfo(b.path).fileName()) < 0;
    });
    int i = 0;
    for (int slot : slotsToSort)
        result[slot] = sortable.at(i++).id;
    try {
        store.reorder(result);
        refresh(selected);
        feedback(selected.size() < 2 ? "已按文件名自然排序。" : "已按文件名排列所选项，其余文件位置不变。",
                 "success");
    } catch (const std::exception &e) {
        warn(errorText(e));
    }
}
void Window::start(QString message, std::function<Result()> task) {
    if (busy || dragging)
        return;
    if (!list) {
        // Capture paths, stream staging or pixels while OLE owns the payload.
        // Let Drop return before initializing controls. Held files stay pinned
        // through this callback and the background copy.
        busy = true;
        QTimer::singleShot(0, this, [this, message, task = std::move(task)]() mutable {
            ensureStation();
            if (edge)
                edge->finishOpening();
            busy = false;
            start(message, std::move(task));
        });
        return;
    }
    busy = true;
    studio->taskState();
    feedback(message);
    miniCount->setText("处理中…");
    full->setEnabled(false);
    progress->setRange(0, 0);
    progress->show();
    worker.setFuture(QtConcurrent::run([task = std::move(task)] {
        try {
            return task();
        } catch (const std::exception &e) {
            return Result{{}, {errorText(e)}, "本次操作未完成。"};
        } catch (...) {
            return Result{{}, {"请检查文件或可用空间。"}, "本次操作未完成。"};
        }
    }));
}
void Window::reportProgress(int index, int total, qint64 done, qint64 size) {
    if (size <= 0 || total <= 0)
        return;
    const int percentage = qBound(0, int((index + double(done) / double(size)) * 100 / total), 99);
    QMetaObject::invokeMethod(
        this,
        [this, percentage, index, total] {
            if (!busy)
                return;
            progress->setRange(0, 100);
            progress->setValue(percentage);
            if (studio)
                studio->progress(percentage);
            miniCount->setText(QString("处理中  %1%").arg(percentage));
            status->setText(QString("正在处理第 %1 / %2 项  ·  %3%").arg(index + 1).arg(total).arg(percentage));
        },
        Qt::QueuedConnection);
}
void Window::addFiles(QStringList files, const QString &followUp, bool fromDrop, const QString &kind) {
    if (busy || dragging)
        return;
    files.removeDuplicates();
    if (files.isEmpty())
        return;
    auto lease = fromDrop ? Transfer::hold(files) : nullptr;
    const auto previous =
        followUp.isEmpty() && isVisible() && (routeIndex == 1 || routeIndex == 2) ? ids() : QStringList();
    start("正在接收文件…",
          [this, files, lease, followUp, kind, previous, useRefs = references, folder = chatFolder] {
              Result r;
              const auto batch = batchId();
              QElapsedTimer tick;
              tick.start();
              for (int i = 0; i < files.size(); ++i) {
                  const auto &path = files.at(i);
                  try {
                      const auto mode = !kind.isEmpty()               ? kind
                                        : Inbox::wechat(path, folder) ? QString("wechat")
                                        : (useRefs && !Inbox::snapshotRequired(path, folder, store.root()))
                                            ? QString("reference")
                                            : QString("copy");
                      const auto record = store.addFile(path, batch, mode, [&](qint64 done, qint64 size) {
                          if (tick.elapsed() >= 65) {
                              reportProgress(i, files.size(), done, size);
                              tick.restart();
                          }
                      });
                      r.selected << record.id;
                  } catch (const std::exception &e) {
                      r.errors << QFileInfo(path).fileName() + "  " + errorText(e);
                  }
              }
              r.message = QString("已暂存 %1 / %2 项。").arg(r.selected.size()).arg(files.size());
              if (!r.errors.isEmpty()) {
                  r.message += "请核对失败项，未自动选择其余文件。";
                  r.selected.clear();
              } else {
                  r.message += "可继续添加，或从所选行拖到其他窗口。";
                  r.selected = previous + r.selected;
                  r.selected.removeDuplicates();
                  r.followUp = followUp;
              }
              return r;
          });
}
bool Window::receive(const QMimeData *data, bool released) {
    if (!data || busy || dragging)
        return false;
#ifdef Q_OS_WIN
    const auto ticket = released ? chatCapture.consume() : ChatAssist::Ticket{};
#endif
    const auto kind = Transfer::classify(data);
    if (kind == Transfer::Content::Files) {
        const auto files = Transfer::paths(data);
        if (!files.isEmpty()) {
            intake(files, true);
#ifdef Q_OS_WIN
            if (ticket.pid && files.size() == 1 && !busy && waiting.size() == 1 && !waiting.first().expired &&
                waiting.first().path == files.first())
                tryDownload(ticket, files.first());
#endif
            return busy || !waiting.isEmpty();
        }
    }
#ifdef Q_OS_WIN
    else if (kind == Transfer::Content::Streams) {
        const auto batch = Streams::read(data);
        if (!batch || batch->files.isEmpty()) {
            feedback(batch && !batch->error.isEmpty() ? batch->error : Transfer::help(), "attention");
            return false;
        }
        start("正在核对虚拟附件…", [this, batch] {
            Result r;
            const auto group = batchId();
            for (const auto &file : batch->files) {
                try {
                    r.selected << store.addFile(file, group, "stream").id;
                } catch (const std::exception &e) {
                    r.errors << QFileInfo(file).fileName() + "  " + errorText(e);
                }
            }
            r.message = QString("已接收 %1 / %2 份附件副本。").arg(r.selected.size()).arg(batch->files.size());
            if (!r.errors.isEmpty())
                r.selected.clear();
            return r;
        });
        return busy;
    }
#endif
    else if (kind == Transfer::Content::Image) {
        QImage image = Transfer::image(data);
        if (image.isNull()) {
            feedback("图片无法读取，或超过单边 32000 像素、4800 万像素上限。", "attention");
            return false;
        }
        if (released && Transfer::resemblesCard(data)) {
            feedback("只收到附件预览，请到微信完成下载后拖入文件。", "attention");
            return false;
        }
        start(released ? "正在接收图片…" : "正在保存截图…", [this, image, released] {
            auto text = released ? QString("仅收到图片像素（%1 × %2），请核对清晰度。")
                                       .arg(image.width())
                                       .arg(image.height())
                                 : QString("截图已保存为 PNG，可直接拖走或转 JPG。");
            return Result{{store.addImage(image, batchId(), released).id}, {}, text};
        });
        return busy;
    }
    feedback(Transfer::help(), "attention");
    if (compact) {
        miniCount->setText("请先另存到本地");
        QTimer::singleShot(3500, this, [this] {
            if (!busy)
                highlight(false);
        });
    }
    return false;
}

void Window::namePdf() {
    if (busy || dragging || ids().isEmpty())
        return;
    bool ok = false;
    const auto name = QInputDialog::getText(this, "合成并命名", "PDF 文件名（不含扩展名）", QLineEdit::Normal,
                                            "图片合并", &ok);
    if (ok && !name.trimmed().isEmpty())
        transform("pdf", name);
}
void Window::chooseLibreOffice() {
#ifdef Q_OS_WIN
    const auto current = Convert::officePath();
    QMessageBox dialog(QMessageBox::Information, "设置 LibreOffice", {}, QMessageBox::NoButton, this);
    dialog.setTextFormat(Qt::PlainText);
    dialog.setText("可使用已安装的 Microsoft Office 或 LibreOffice 转换 DOCX、XLSX 和 PPTX。\n\n"
                   "仅从可信安装目录的 program 文件夹选择 soffice.com 或 soffice.exe。"
                   "此设置仅保存在当前用户的电脑上。\n\n当前 LibreOffice\n" +
                   (current.isEmpty() ? QString("未检测到") : QDir::toNativeSeparators(current)));
    auto *pickLocal = dialog.addButton("选择程序", QMessageBox::AcceptRole);
    auto *reset = dialog.addButton("恢复检测", QMessageBox::ActionRole);
    dialog.setDefaultButton(dialog.addButton("返回", QMessageBox::RejectRole));
    dialog.exec();
    if (dialog.clickedButton() == reset) {
        if (Convert::saveOfficePath({}))
            feedback("已恢复自动检测。");
        else
            warn("无法更新引擎设置。");
        if (studio)
            studio->refreshEngines();
        actions();
        return;
    }
    if (dialog.clickedButton() != pickLocal)
        return;
    const auto program = QFileDialog::getOpenFileName(
        this, "选择可信的 LibreOffice 程序", current.isEmpty() ? QString() : QFileInfo(current).absolutePath(),
        "LibreOffice (soffice.com soffice.exe)");
    if (program.isEmpty())
        return;
    start("正在验证 LibreOffice 发布者…", [program, selection = ids()] {
        if (!Convert::saveOfficePath(program))
            throw std::runtime_error("无法验证 LibreOffice 官方签名或保存设置。请使用官方完整安装目录。");
        return Result{selection, {}, "已连接本机 LibreOffice。"};
    });
#endif
}
QString Window::chooseEngine(const QStringList &files) {
    const auto libre = Convert::officePath();
    bool ms = true, anyMs = false;
    QSet<QString> known;
    QStringList officeTypes, libreTypes;
    for (const auto &path : files) {
        const auto ext = QFileInfo(path).suffix().toLower();
        if (!known.contains(ext)) {
            const bool native = Convert::hasNativeOffice(path);
            ms &= native;
            anyMs |= native;
            known.insert(ext);
            (native ? officeTypes : libreTypes).append(ext.toUpper());
        }
    }
    if (!ms && libre.isEmpty()) {
        feedback("未找到空闲且可用的办公引擎。可指定本机 LibreOffice，或关闭相应 Office 程序后重试。",
                 "attention");
        chooseLibreOffice();
        return {};
    }
    QDialog dialog(this);
    dialog.setWindowTitle("文档转 PDF");
    auto *box = new QVBoxLayout(&dialog);
    box->setContentsMargins(22, 20, 22, 18);
    box->setSpacing(14);
    box->addWidget(labelOf(QString("将 %1 份文档分别转为 PDF").arg(files.size()), "title"));
    auto *choice = new EngineChoice;
    choice->setAccessibleName("本机文档转换引擎");
    choice->setCursor(Qt::PointingHandCursor);
    if (anyMs && !libre.isEmpty())
        choice->addItem("自动选择 · 优先使用空闲的 Microsoft Office", "auto");
    if (ms)
        choice->addItem("Microsoft Office · 本机安装", Convert::nativeOffice());
    if (!libre.isEmpty())
        choice->addItem("LibreOffice · 本地独立配置", libre);
    box->addWidget(choice);
    auto *strategy = labelOf({}, "captionStrong");
    strategy->setWordWrap(true);
    auto showStrategy = [=] {
        const bool autoChoice = choice->currentData().toString() == "auto";
        strategy->setVisible(autoChoice && !libreTypes.isEmpty());
        if (autoChoice && !libreTypes.isEmpty())
            strategy->setText(officeTypes.join("、") + " 使用 Microsoft Office\n" + libreTypes.join("、") +
                              " 使用 LibreOffice");
    };
    connect(choice, &QComboBox::currentIndexChanged, &dialog, showStrategy);
    box->addWidget(strategy);
    showStrategy();
    auto *explain = labelOf(
        "只转换来源可信的文档。外部引擎可能访问网络，转换后请核对公式、字体和分页。结果会作为新文件保留。",
        "caption");
    explain->setWordWrap(true);
    explain->setMinimumWidth(330);
    box->addWidget(explain);
    auto *line = row(box);
    auto *no = actionButton("取消");
    auto *yes = actionButton("开始转换", {}, "primary");
    line->addStretch();
    addButton(line, no, [&] { dialog.reject(); });
    addButton(line, yes, [&] { dialog.accept(); });
    no->setFocus();
    dialog.resize(394, dialog.sizeHint().height());
    return dialog.exec() == QDialog::Accepted ? choice->currentData().toString() : QString();
}
void Window::transform(const QString &op, const QString &name) {
    const auto selected = ids();
    if (busy || dragging || selected.isEmpty())
        return;
    QString engine;
    if (op == "office") {
        try {
            engine = chooseEngine(store.paths(selected));
        } catch (const std::exception &e) {
            warn(errorText(e));
            return;
        }
        if (engine.isEmpty())
            return;
    }
    start("正在转换，完成后结果会自动回到暂存区…", [this, selected, op, engine, name] {
        Result r;
        const auto files = store.paths(selected);
        const auto batch = batchId();
        for (int i = 0; i < files.size();) {
            const auto &file = files.at(i);
            const auto active = op == "office" && engine == "auto" ? Convert::preferredEngine(file) : engine;
            const int group = op == "office" ? Convert::officeGroupSize(files, i, active) : 1;
            try {
                QTemporaryDir dir;
                if (!dir.isValid())
                    throw std::runtime_error("无法创建转换工作目录。");
                if (op == "office") {
                    const auto converted = Convert::officeToPdfs(files.mid(i, group), dir.path(), active);
                    for (int j = 0; j < group; ++j) {
                        const auto &result = converted.at(j);
                        const auto label = QFileInfo(files.at(i + j)).fileName() + "  ";
                        if (!result.error.isEmpty()) {
                            r.errors << label + result.error;
                            continue;
                        }
                        try {
                            r.selected << store.addFile(result.path, batch, "result").id;
                        } catch (const std::exception &e) {
                            r.errors << label + errorText(e);
                        }
                    }
                } else {
                    const auto product = op == "pdf" ? Convert::imagesToPdf(files, dir.path(), name)
                                                     : Convert::reencode(file, dir.path(), op);
                    r.selected << store.addFile(product, batch, "result").id;
                }
            } catch (const std::exception &e) {
                for (int j = 0; j < group; ++j)
                    r.errors << (op == "pdf" ? "整份 PDF  " : QFileInfo(files.at(i + j)).fileName() + "  ") +
                                    errorText(e);
            }
            if (op == "pdf")
                break;
            i += group;
            if (i < files.size())
                reportProgress(i, files.size(), 0, 1);
        }
        if (r.errors.isEmpty())
            r.message = QString("已生成 %1 份结果并选中，可直接拖出或另存。").arg(r.selected.size());
        else {
            r.message = QString("已生成 %1 份，失败 %2 项。请核对失败项，已生成的文件会保留。")
                            .arg(r.selected.size())
                            .arg(r.errors.size());
            r.selected.clear();
        }
        return r;
    });
}
void Window::copyPixels() {
    const auto selected = ids();
    if (busy || dragging || selected.size() != 1 || copyImage->isHidden())
        return;
    quint32 sequence = 0;
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == "windows")
        sequence = GetClipboardSequenceNumber();
#endif
    start("正在准备剪贴板图片…", [this, selected, sequence] {
        Result r;
        r.selected = selected;
        r.pixels = Convert::clipboardImage(store.paths(selected).first());
        r.clipboardSequence = sequence;
        return r;
    });
}
void Window::sendOut(bool drag, QListWidget *source) {
    if (busy || dragging || !list)
        return;
    // The main station, edge panel and copy manager all have different orders.
    // Snapshot the originating view before OLE starts its nested event loop.
    auto *view = source ? source : list;
    QStringList selected;
    for (int i = 0; i < view->count(); ++i) {
        const auto *item = view->item(i);
        if (item->isSelected() && !item->isHidden())
            selected << item->data(Qt::UserRole).toString();
    }
    if (selected.isEmpty())
        return;
    try {
        const auto paths = store.paths(selected);
        auto *mime = Transfer::outgoing(paths);
        if (drag) {
            dragging = true;
            auto *d = new QDrag(view);
            d->setMimeData(mime);
            QPixmap badge(316, 90);
            badge.setDevicePixelRatio(2);
            badge.fill(Qt::transparent);
            QPainter paint(&badge);
            paint.setRenderHint(QPainter::Antialiasing);
            paint.setPen(Qt::NoPen);
            paint.setBrush(QColor(28, 67, 166, 237));
            paint.drawRoundedRect(QRectF(0, 0, 158, 45), 12, 12);
            glyph("copy", Qt::white).paint(&paint, QRect(13, 12, 21, 21));
            paint.setPen(Qt::white);
            paint.drawText(QRect(41, 0, 112, 45), Qt::AlignCenter, QString("复制 %1 个文件").arg(paths.size()));
            paint.end();
            d->setPixmap(badge);
            d->setHotSpot(QPoint(9, 9));
            const auto action = d->exec(Qt::CopyAction, Qt::CopyAction);
            dragging = false;
            if (action != Qt::IgnoreAction)
                markShared(selected);
            feedback(action == Qt::IgnoreAction ? "拖出已取消或目标未接收，副本仍保留。"
                                                : "请到目标窗口核对文件。站内副本仍保留。");
        } else {
            auto *clip = QApplication::clipboard();
            clip->setMimeData(mime);
            if (!clip->ownsClipboard() && QGuiApplication::platformName() == "windows")
                feedback("剪贴板正被其他应用占用，请重试。", "attention");
            else {
                markShared(selected);
                feedback(QString("已复制 %1 项，请在目标粘贴并核对后再清理。").arg(paths.size()), "success");
            }
        }
    } catch (const std::exception &e) {
        dragging = false;
        warn(errorText(e));
    }
}
void Window::exportTo() {
    if (busy || dragging || ids().isEmpty())
        return;
    const auto selected = ids();
    const auto folder = QFileDialog::getExistingDirectory(
        this, "选择另存目录", {}, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (folder.isEmpty())
        return;
    start("正在保存到所选文件夹…", [this, selected, folder] {
        Result r;
        r.selected = selected;
        const auto files = store.paths(selected);
        QElapsedTimer tick;
        tick.start();
        for (int i = 0; i < selected.size(); ++i) {
            try {
                store.exportFile(selected.at(i), folder, [&](qint64 done, qint64 size) {
                    if (tick.elapsed() >= 65) {
                        reportProgress(i, selected.size(), done, size);
                        tick.restart();
                    }
                });
            } catch (const std::exception &e) {
                r.errors << QFileInfo(files.at(i)).fileName() + "  " + errorText(e);
            }
        }
        r.message = QString("已另存 %1 / %2 项，原件和站内副本保留。")
                        .arg(files.size() - r.errors.size())
                        .arg(files.size());
        return r;
    });
}
void Window::preview() {
    if (busy || dragging || ids().size() != 1)
        return;
    try {
        const auto path = store.paths(ids()).first();
        const auto it =
            std::find_if(rows.cbegin(), rows.cend(), [&](const Item &item) { return item.path == path; });
        if (it == rows.cend())
            return;
        if (it->kind == "result" && path.endsWith(".pdf", Qt::CaseInsensitive)) {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
                warn("找不到可用的 PDF 阅读器，请另存后打开。");
        } else if (Convert::isImage(path)) {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            auto sz = reader.size();
            const auto format = reader.format().toLower();
            if (!Convert::allowedImageFormat(format) || sz.isEmpty() ||
                qint64(sz.width()) * sz.height() > 48000000 || sz.width() > 32000 || sz.height() > 32000) {
                warn("该图片尺寸或格式不支持预览。");
                return;
            }
            QSize limit = screen()->availableGeometry().size() * 0.72;
            if (sz.width() > limit.width() || sz.height() > limit.height())
                reader.setScaledSize(sz.scaled(limit, Qt::KeepAspectRatio));
            auto image = reader.read();
            if (image.isNull()) {
                warn("图片读取失败。");
                return;
            }
            QDialog dialog(this);
            dialog.setWindowTitle(QFileInfo(path).fileName());
            auto *box = new QVBoxLayout(&dialog);
            auto *preview = new QLabel;
            auto pix = QPixmap::fromImage(image);
            if (pix.width() > limit.width() || pix.height() > limit.height())
                pix = pix.scaled(limit, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            preview->setPixmap(pix);
            box->addWidget(preview);
            dialog.exec();
        } else
            status->setText("可双击预览常用图片及本站生成的 PDF。其他文件请另存后查看。");
    } catch (const std::exception &e) {
        warn(errorText(e));
    }
}
void Window::trash() {
    const auto selected = ids();
    if (busy || dragging || selected.isEmpty())
        return;
    QStringList files;
    int refs = 0;
    try {
        for (const auto &id : selected) {
            auto entry = std::find_if(rows.cbegin(), rows.cend(), [&](const auto &e) { return e.id == id; });
            if (entry != rows.cend()) {
                if (entry->protectedItem()) {
                    warn("所选文件含收藏或固定项。请先取消保护，再清理。");
                    return;
                }
                if (entry->reference()) {
                    ++refs;
                    files << entry->path;
                    continue;
                }
            }
            const auto state = store.state(id);
            if (state == Shelf::State::Available)
                continue;
            if (selected.size() > 1) {
                warn("存在缺失或已变更的副本。未清理任何项目，请单独选中异常项后点清理。");
                return;
            }
            const auto row =
                std::find_if(rows.cbegin(), rows.cend(), [&](const auto &r) { return r.id == id; });
            const auto name = row == rows.cend() ? QString() : QFileInfo(row->path).fileName();
            if (!confirm(
                    this, state == Shelf::State::Missing ? "副本缺失" : "副本已变更或无法核验",
                    name +
                        "\n\n只移除这条暂存记录，磁盘文件保持原样。移除后，已变更的文件需从暂存目录自行取回。"
                        "\n" +
                        QDir::toNativeSeparators(store.root() + "/files"),
                    "仅移除记录"))
                return;
            store.forgetAnomaly(id);
            refresh();
            feedback("已移除异常记录，未删除磁盘文件。", "success");
            return;
        }
        for (const auto &f : rows)
            if (selected.contains(f.id) && !f.reference())
                files << store.paths({f.id}).first();
    } catch (const std::exception &e) {
        warn(errorText(e));
        return;
    }
    QStringList preview;
    for (const auto &p : files.mid(0, 5))
        preview << QFileInfo(p).fileName();
    if (files.size() > 5)
        preview << QString("以及其他 %1 项").arg(files.size() - 5);
    auto explanation = QString("仅移除 %1 条原件引用，不删除原件。").arg(refs);
    if (files.size() > refs)
        explanation +=
            "\n" + QString("将 %1 份站内副本移入回收站。请先完成粘贴或另存。").arg(files.size() - refs);
    if (!confirm(this, QString("清理 %1 项").arg(files.size()), preview.join("\n") + "\n\n" + explanation,
                 files.size() == refs ? "仅移除记录" : "移入回收站"))
        return;
    start("正在清理所选记录…", [this, selected] {
        Result r;
        int done = 0;
        for (const auto &id : selected) {
            try {
                store.trash(id);
                ++done;
            } catch (const std::exception &e) {
                r.errors << errorText(e);
                break;
            }
        }
        r.message = r.errors.isEmpty() ? QString("已处理 %1 条记录，原件留在原处。").arg(done)
                                       : QString("已处理 %1 项，清理中断。请检查回收站和暂存区。").arg(done);
        return r;
    });
}
