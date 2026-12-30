#include "edge.h"
#include "support.h"
#include "window.h"
#include "browser.h"
#include "transfer.h"
#include "convert.h"
#include <algorithm>
#include <cstring>

namespace {
// The cold drop target must not initialize Qt's entire font database inside
// IDropTarget::DragEnter. Use a small, disposable system-text bitmap here only.
void quickCaption(QPainter &p, QRect box, const QString &text, int px, QColor ink, bool bold = false) {
#ifdef Q_OS_WIN
    const auto scale = p.device()->devicePixelRatioF();
    const int width = qMax(1, qRound(box.width() * scale)), height = qMax(1, qRound(box.height() * scale));
    if (width > 4096 || height > 1024)
        return;
    BITMAPINFO info{};
    auto &h = info.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = width;
    h.biHeight = -height;
    h.biPlanes = 1;
    h.biBitCount = 32;
    h.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return;
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap && bits) {
        auto prev = SelectObject(dc, bitmap);
        auto font = CreateFontW(-qRound(px * scale), 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE,
                                FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
        auto oldFont = font ? SelectObject(dc, font) : nullptr;
        std::memset(bits, 255, size_t(width) * height * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(ink.red(), ink.green(), ink.blue()));
        RECT area{0, 0, width, height};
        DrawTextW(dc, reinterpret_cast<const wchar_t *>(text.utf16()), int(text.size()), &area,
                  DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        GdiFlush();
        auto *pixels = static_cast<quint32 *>(bits);
        for (int i = 0; i < width * height; ++i)
            pixels[i] |= 0xff000000u;
        QImage label(static_cast<uchar *>(bits), width, height, width * 4, QImage::Format_RGB32);
        p.drawImage(box, label);
        if (oldFont)
            SelectObject(dc, oldFont);
        if (font)
            DeleteObject(font);
        SelectObject(dc, prev);
    }
    if (bitmap)
        DeleteObject(bitmap);
    DeleteDC(dc);
#else
    QFont f = p.font();
    f.setPixelSize(px);
    f.setBold(bold);
    p.setFont(f);
    p.setPen(ink);
    p.drawText(box, Qt::AlignCenter, text);
#endif
}
QPoint boundCorner(const QRect &area, const QSize &size, QPoint topLeft) {
    return QPoint(qBound(area.x(), topLeft.x(), area.x() + area.width() - size.width()),
                  qBound(area.y(), topLeft.y(), area.y() + area.height() - size.height()));
}
QColor lightened(const QColor &a, int amount) {
    return QColor(a.red() + (255 - a.red()) * amount / 100, a.green() + (255 - a.green()) * amount / 100,
                  a.blue() + (255 - a.blue()) * amount / 100);
}
} // namespace

QRect EdgePanel::frame(QRect area, Side style, double ratio, int length, int width, bool expanded,
                       QPoint freeCorner) {
    if (!area.isValid())
        return {};
    ratio = qBound(0., ratio, 1.);
    const bool top = style == Top;
    const auto size = (expanded || style == Free ? QSize(408, 490)
                       : top                     ? QSize(length, width)
                                                 : QSize(width, length))
                          .boundedTo(area.size());
    if (style == Free)
        return {boundCorner(area, size, freeCorner), size};
    const int span = top ? area.width() : area.height();
    const int grip = qMin(span, length);
    const auto center = qRound((span - grip) * ratio) + grip / 2;
    QPoint p;
    if (top)
        p = QPoint(area.x() + center - size.width() / 2, area.y());
    else
        p = QPoint(style == Left ? area.x() : area.right() + 1 - size.width(),
                   area.y() + center - size.height() / 2);
    return {boundCorner(area, size, p), size};
}
EdgePanel::EdgePanel(Window &owner)
    : QWidget(nullptr,
              Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint),
      host(owner), configFile(owner.preferences()) {
    setWindowTitle("YF box · 贴边接收条");
    setObjectName("edgeWindow");
    setAccessibleName("YF box 接收条，单击打开，拖入文件后松手接收");
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAcceptDrops(true);
    setMouseTracking(true);
    const QSettings prefs(configFile, QSettings::IniFormat);
    auto read = [&](QString name, QVariant fallback = {}) { return prefs.value("edge/" + name, fallback); };
    enabled = read("enabled", true).toBool();
    placement = static_cast<Side>(qBound(0, read("side", 0).toInt(), 3));
    fraction = qBound(0., read("offset", .5).toDouble(), 1.);
    monitor = read("display").toString();
    corner = read("origin", QPoint(100, 100)).toPoint();
    breadth = qBound(8, read("width", 15).toInt(), 34);
    length = qBound(72, read("length", 126).toInt(), 300);
    opacity = qBound(35, read("opacity", 94).toInt(), 100);
    const QColor custom(read("tint", tint.name()).toString());
    if (custom.isValid())
        tint = custom;
    autoHide = read("hideFullscreen", false).toBool();
    foldTimer.setSingleShot(true);
    foldTimer.setTimerType(Qt::PreciseTimer);
    connect(&foldTimer, &QTimer::timeout, this, [this] {
        if (!open || placement == Free || stay || inbound || pressed)
            return;
        if (host.busy || host.dragging || QApplication::activeModalWidget() ||
            QApplication::activePopupWidget() || waiting || handlingDrop) {
            if (!waiting)
                foldTimer.start(350);
            return;
        }
        if (outsideOnly && geometry().contains(QCursor::pos()))
            return;
        fold();
    });
    fullscreenTimer.setInterval(1200);
    fullscreenTimer.setTimerType(Qt::VeryCoarseTimer);
    connect(&fullscreenTimer, &QTimer::timeout, this, [this] { fullScreenCheck(); });
    for (auto *screen : qApp->screens())
        watchScreen(screen);
    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *s) {
        watchScreen(s);
        updateScreen();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *) { updateScreen(); });
}
EdgePanel::~EdgePanel() {
    if (slide)
        slide->stop();
}

void EdgePanel::save() {
    QSettings prefs(configFile, QSettings::IniFormat);
    prefs.beginGroup("edge");
    prefs.setValue("enabled", enabled);
    prefs.setValue("side", int(placement));
    prefs.setValue("offset", fraction);
    prefs.setValue("display", monitor);
    prefs.setValue("origin", corner);
    prefs.setValue("length", length);
    prefs.setValue("width", breadth);
    prefs.setValue("tint", tint.name());
    prefs.setValue("opacity", opacity);
    prefs.setValue("hideFullscreen", autoHide);
    prefs.sync();
    if (prefs.status() != QSettings::NoError)
        host.feedback("贴边设置暂时无法保存。", "attention");
}
void EdgePanel::watchScreen(QScreen *s) {
    connect(s, &QScreen::availableGeometryChanged, this, [this] { updateScreen(); });
    connect(s, &QScreen::geometryChanged, this, [this] { updateScreen(); });
    connect(s, &QScreen::logicalDotsPerInchChanged, this, [this] { updateScreen(); });
}
void EdgePanel::updateScreen() {
    QTimer::singleShot(120, this, [this] {
        if (enabled && !moving && !inbound)
            position();
    });
}
QScreen *EdgePanel::preferredScreen() const {
    for (auto *s : qApp->screens())
        if (s->name() == monitor)
            return s;
    return qApp->primaryScreen();
}
void EdgePanel::fullScreenCheck() {
    if (!enabled || pressed || inbound || host.dragging || host.busy || waiting || popped)
        return;
    bool hideIt = false;
#ifdef Q_OS_WIN
    if (autoHide && QGuiApplication::platformName() == "windows") {
        const auto fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg)
            GetWindowThreadProcessId(fg, &pid);
        if (fg && pid != GetCurrentProcessId() && fg != GetShellWindow() && fg != GetDesktopWindow() &&
            !IsIconic(fg) && IsWindowVisible(fg) && IsWindow(HWND(winId()))) {
            RECT r{};
            MONITORINFO info{sizeof(MONITORINFO)};
            const auto display = MonitorFromWindow(fg, MONITOR_DEFAULTTONULL);
            wchar_t cls[96] = {};
            GetClassNameW(fg, cls, 96);
            if (display && display == MonitorFromWindow(HWND(winId()), MONITOR_DEFAULTTONEAREST) &&
                GetWindowRect(fg, &r) && GetMonitorInfoW(display, &info) && wcscmp(cls, L"WorkerW") &&
                wcscmp(cls, L"Progman") && wcscmp(cls, L"Shell_TrayWnd")) {
                const auto &m = info.rcMonitor;
                hideIt = r.left <= m.left && r.top <= m.top && r.right >= m.right && r.bottom >= m.bottom;
            }
        }
    }
#endif
    if (hideIt != suppressed) {
        suppressed = hideIt;
        if (hideIt)
            hide();
        else
            makeVisible();
    }
}
void EdgePanel::position(bool animate) {
    auto *s = preferredScreen();
    if (!s)
        return;
    auto area = s->availableGeometry();
    if (windowHandle() && windowHandle()->screen() != s && !inbound)
        windowHandle()->setScreen(s);
    const auto bounds = frame(area, placement, fraction, length, breadth, open, corner);
    if (bounds.isValid() && geometry() != bounds)
        setGeometry(bounds);
    if (!open) {
        if (slide)
            slide->stop();
        if (panel)
            panel->hide();
        setCursor(Qt::PointingHandCursor);
    } else if (panel) {
        unsetCursor();
        const int gap = 7;
        const auto dest = rect().adjusted(gap, gap, -gap, -gap);
        slide->stop();
        panel->setGeometry(dest);
        panel->show();
        if (animate && placement != Free && QApplication::isEffectEnabled(Qt::UI_AnimateMenu)) {
            const auto delta = placement == Top ? QPoint(0, -32) : QPoint(placement == Left ? -32 : 32, 0);
            slide->setStartValue(dest.topLeft() + delta);
            slide->setEndValue(dest.topLeft());
            slide->start();
        }
    }
    update();
}
void EdgePanel::makeVisible() {
    if (!enabled)
        return;
    position();
    if (!suppressed && !isVisible())
        show();

    if (autoHide) {
        if (!fullscreenTimer.isActive())
            fullscreenTimer.start();
    } else
        fullscreenTimer.stop();
}
void EdgePanel::launch(bool requestedOpen) {
    if (!enabled && !requestedOpen)
        return;
    if (!enabled) {
        enabled = true;
        save();
    }
    suppressed = false;
    if (requestedOpen || placement == Free)
        expand(false);
    else {
        open = false;
        makeVisible();
        fullScreenCheck();
    }
}
void EdgePanel::dismiss() {
    if (inbound || host.dragging)
        return;
    enabled = false;
    open = false;
    stay = false;
    foldTimer.stop();
    fullscreenTimer.stop();
    if (wechat)
        wechat->cancel();
    if (folders)
        folders->cancel();
    hide();
    save();
}
void EdgePanel::toggle() {
    if (open && isVisible())
        fold();
    else
        launch(true);
}
void EdgePanel::dock(Side side) {
    if (inbound || host.dragging)
        return;
    if (side == Free) {
        corner = geometry().topLeft();
        if (!open && preferredScreen()) {
            auto r = frame(preferredScreen()->availableGeometry(), placement, fraction, length, breadth, true,
                           corner);
            corner = r.topLeft() + QPoint(placement == Right ? -36 : 36, placement == Top ? 36 : 0);
        }
    }
    if ((side == Top) != (placement == Top))
        fraction = .5;
    placement = side;
    enabled = true;
    suppressed = false;
    if (side == Free)
        expand(false);
    else {
        stay = false;
        fold();
        makeVisible();
    }
    save();
}
void EdgePanel::expand(bool fromDrag) {
    if (!enabled)
        return;
    foldTimer.stop();
    goodReceipt = false;
    const bool animate = !open;
    open = true;
    if (!panel && !host.list) {
        inbound = fromDrag;
        earlyText.clear();
        position();
        if (!isVisible())
            makeVisible();
        repaint();
        if (fromDrag)
            return;
    }
    host.ensureStation();
    if (!panel)
        prepare();
    if (fromDrag) {
        inbound = true;
        choosePage(0);
    } else if (animate)
        choosePage(active);
    else
        refresh();
    position(animate);
    if (!isVisible())
        makeVisible();
    if (!fromDrag) {
        raise();
        activateWindow();
        if (active < 2)
            items->setFocus(Qt::ShortcutFocusReason);
    }
    if (autoHide && !fullscreenTimer.isActive())
        fullscreenTimer.start();
}
void EdgePanel::finishOpening() {
    if (panel || !open)
        return;
    host.ensureStation();
    prepare();
    choosePage(0);
    position();
    if (!earlyText.isEmpty())
        message(earlyText, earlyTone);
    if (!host.waiting.isEmpty())
        host.updateWaiting();
}
void EdgePanel::fold() {
    if (host.dragging || inbound || handlingDrop)
        return;
    if (placement == Free) {
        dismiss();
        return;
    }
    open = stay = goodReceipt = false;
    if (pin)
        pin->setChecked(false);
    foldTimer.stop();
    if (folders)
        folders->cancel();
    if (wechat)
        wechat->cancel();
    if (items) {
        QSignalBlocker guard(items);
        items->clear();
    }
    host.thumbTimer.start();
    position();
    if (enabled && !suppressed && !isVisible())
        show();
}
void EdgePanel::hideLater(int delay, bool requireOutside) {
    if (placement == Free || !open || stay || inbound || waiting)
        return;
    outsideOnly = requireOutside;
    foldTimer.start(delay);
}
void EdgePanel::stickTo(QPoint p) {
    auto *s = qApp->screenAt(p);
    if (!s)
        return;
    monitor = s->name();
    const auto area = s->availableGeometry();
    if (p.y() - area.y() < 20 || (placement == Top && p.y() - area.y() < 52))
        placement = Top;
    else
        placement = p.x() < area.center().x() ? Left : Right;
    const int span = placement == Top ? area.width() : area.height();
    const int n = placement == Top ? p.x() - area.x() : p.y() - area.y();
    fraction = qBound(0., double(n - length / 2) / qMax(span - length, 1), 1.);
    position();
}
void EdgePanel::enterEvent(QEnterEvent *) {
    hovering = true;
    if (outsideOnly)
        foldTimer.stop();
    update();
}
void EdgePanel::leaveEvent(QEvent *) {
    hovering = false;
    update();
    if (open && !pressed && !inbound && !popped && !goodReceipt)
        hideLater(450, true);
}
void EdgePanel::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton || inbound || host.dragging || (open && e->position().y() > 58))
        return;
    foldTimer.stop();
    pressed = true;
    moving = false;
    downAt = e->globalPosition().toPoint();
    original = pos();
    e->accept();
}
void EdgePanel::mouseMoveEvent(QMouseEvent *e) {
    if (!pressed || !(e->buttons() & Qt::LeftButton))
        return;
    const auto point = e->globalPosition().toPoint(), delta = point - downAt;
    if (!moving && delta.manhattanLength() < QApplication::startDragDistance())
        return;
    moving = true;
    if (!open)
        stickTo(point);
    else {
        if (auto *s = qApp->screenAt(point)) {
            monitor = s->name();
            placement = Free;
            corner = boundCorner(s->availableGeometry(), size(), original + delta);
            position();
        }
    }
}
void EdgePanel::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton || !pressed)
        return;
    const auto point = e->globalPosition().toPoint();
    pressed = false;
    if (moving) {
        moving = false;
        if (!open)
            stickTo(point);
        else if (auto *s = preferredScreen()) {
            const auto a = s->availableGeometry();
            if (x() - a.x() <= 20 || a.right() - geometry().right() <= 20 || y() - a.y() <= 20) {
                auto center = geometry().center();
                if (x() - a.x() <= 20)
                    center.setX(a.x());
                else if (a.right() - geometry().right() <= 20)
                    center.setX(a.right());
                else
                    center.setY(a.y());
                stickTo(center);
                fold();
            }
        }
        save();
    } else if (!open)
        expand(false);
    e->accept();
}
void EdgePanel::closeEvent(QCloseEvent *e) {
    e->ignore();
    fold();
}

void EdgePanel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    if (!open) {
        p.setOpacity(hovering || inbound ? 1 : opacity / 100.);
        const auto color = host.busy ? QColor("#148877") : waiting ? QColor("#DB7923") : tint;
        const bool top = placement == Top;
        QLinearGradient g(QPointF(0, 0), QPointF(width(), height()));
        g.setColorAt(0, lightened(color, 34));
        g.setColorAt(.6, color);
        g.setColorAt(1, color.darker(116));
        p.setBrush(g);
        QRectF body(rect());
        const qreal radius = qMin<qreal>(breadth * .67, 13.);
        if (placement == Right)
            body.adjust(.4, .4, radius, -.4);
        else if (placement == Left)
            body.adjust(-radius, .4, -.4, -.4);
        else
            body.adjust(.4, -radius, -.4, -.4);
        p.drawRoundedRect(body, radius, radius);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 60), 1));
        p.drawRoundedRect(body.adjusted(.7, .7, -.7, -.7), radius, radius);
        const QPointF center(width() / 2., height() / 2.);
        const auto delta = top ? QPointF(14, 0) : QPointF(0, 14);
        p.setPen(QPen(QColor(255, 255, 255, hovering ? 255 : 214), 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(center - delta, center + delta);
        if (!host.rows.isEmpty() || waiting) {
            p.setPen(Qt::NoPen);
            p.setBrush(waiting ? QColor("#FFE8BD") : QColor("#87F2DB"));
            p.drawEllipse(top ? QPointF(width() - 15., center.y()) : QPointF(center.x(), 15.), 2.5, 2.5);
        }
        return;
    }
    // Retain a non-zero alpha at the outermost edge for uninterrupted OLE drops.
    p.fillRect(rect(), QColor(18, 36, 82, 2));
    for (int i = 6; i > 0; --i) {
        p.setBrush(QColor(5, 29, 74, 5 + (7 - i) * 2));
        p.drawRoundedRect(QRectF(rect()).adjusted(i, i + 1, -i, -i + 1), 19, 19);
    }
    p.setBrush(Qt::white);
    p.setPen(QPen(inbound ? tint : QColor("#D5E2FA"), inbound ? 2. : 1.));
    p.drawRoundedRect(QRectF(rect()).adjusted(6, 6, -6, -6), 16, 16);
    if (!panel) {
        const auto center = rect().center();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#B7CFFE"), 1.6, Qt::DashLine));
        p.drawRoundedRect(rect().adjusted(22, 22, -22, -22), 15, 15);
        p.drawPixmap(QRect(center.x() - 72, center.y() - 99, 144, 101), dropIllustration(144));
        quickCaption(p, QRect(29, center.y() + 20, width() - 58, 36),
                     inbound     ? "松开即可暂存"
                     : host.busy ? "正在接收文件…"
                                 : "正在打开 YF box…",
                     20, QColor("#19418E"), true);
        quickCaption(p, QRect(29, center.y() + 60, width() - 58, 28),
                     inbound ? "移出即可取消，原件留在原处" : "YF box  ·  Windows", 13, QColor("#627A9D"));
    }
    if (placement != Free) {
        p.setPen(QPen(tint, 3, Qt::SolidLine, Qt::RoundCap));
        if (placement == Top)
            p.drawLine(width() / 2 - 24, 7, width() / 2 + 24, 7);
        else {
            const int x = placement == Right ? width() - 7 : 7;
            p.drawLine(x, height() / 2 - 24, x, height() / 2 + 24);
        }
    }
}
void EdgePanel::prepare() {
    panel = new QWidget(this);
    panel->setObjectName("edgePanel");
    panel->setStyleSheet("QPushButton#tab {background:transparent;border-color:transparent;color:#516985;"
                         "padding:5px 3px;} QPushButton#tab:checked {background:white;color:#1E53C5;"
                         "border-color:#DDE6FA;font-weight:600;} QFrame#tabs{background:#F0F4FB;"
                         "border-radius:10px;} QPushButton#tab:hover{color:#1E53C5;}"
                         "QPushButton#pending{background:#FFF4DC;color:#8F5022;border:none;padding:5px;}"
                         "QPushButton#primary{min-height:21px;font-size:13px;}"
                         "QPushButton#flat,QPushButton#link{padding:4px 5px;}");
    slide = new QPropertyAnimation(panel, "pos", this);
    slide->setDuration(140);
    slide->setEasingCurve(QEasingCurve::OutCubic);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(14, 10, 14, 12);
    layout->setSpacing(8);
    auto *head = new QHBoxLayout;
    head->setSpacing(5);
    auto *logo = new QLabel;
    logo->setPixmap(glyph("logo").pixmap(30, 30));
    head->addWidget(logo);
    head->addWidget(labelOf("YF box", "title"));
    head->addStretch();
    auto *tip = actionButton("打赏", "heart", "edgeSupport");
    tip->setToolTip("自愿支持作者，所有功能永久免费");
    auto *home = actionButton("文件站", {}, "link");
    pin = actionButton("", "pin", "flat");
    pin->setToolTip("保持展开");
    pin->setCheckable(true);
    auto *menu = actionButton("", "more", "flat");
    menu->setToolTip("接收条选项");
    auto *close = actionButton("", "fold", "flat");
    close->setToolTip("收起小窗  Esc");
    for (auto *b : {tip, home, pin, menu, close})
        head->addWidget(b);
    layout->addLayout(head);
    connect(tip, &QPushButton::clicked, this, [this] {
        foldTimer.stop();
        {
            QScopedValueRollback<bool> guard(popped, true);
            Support::show(this);
        }
        if (!geometry().contains(QCursor::pos()))
            hideLater(450, true);
    });
    connect(home, &QPushButton::clicked, this, [this] {
        syncSelection();
        host.openPage(0);
        if (placement != Free)
            fold();
    });
    connect(pin, &QPushButton::toggled, this, [this](bool on) {
        stay = on;
        if (stay)
            foldTimer.stop();
        pin->setToolTip(stay ? "恢复自动收起" : "保持展开");
    });
    connect(menu, &QPushButton::clicked, this, [this, menu] {
        QContextMenuEvent e(QContextMenuEvent::Mouse, menu->pos(),
                            menu->mapToGlobal(QPoint(0, menu->height())));
        contextMenuEvent(&e);
    });
    connect(close, &QPushButton::clicked, this, [this] { fold(); });
    auto *tabFrame = new QFrame;
    tabFrame->setObjectName("tabs");
    auto *segments = new QHBoxLayout(tabFrame);
    segments->setContentsMargins(3, 3, 3, 3);
    segments->setSpacing(2);
    tabs = new QButtonGroup(this);
    int i = 0;
    for (QString title : QStringList{"暂存", "历史", "文件夹", "微信"}) {
        auto *b = actionButton(title, {}, "tab");
        b->setCheckable(true);
        tabs->addButton(b, i++);
        segments->addWidget(b, 1);
    }
    connect(tabs, &QButtonGroup::idClicked, this, [this](int value) { choosePage(value); });
    layout->addWidget(tabFrame);
    pending = actionButton("等待附件…", {}, "pending");
    pending->setVisible(waiting > 0);
    connect(pending, &QPushButton::clicked, this, [this] { host.showWaiting(); });
    layout->addWidget(pending);
    pages = new QStackedWidget;
    layout->addWidget(pages, 1);
    auto *shelf = new QWidget;
    auto *body = new QVBoxLayout(shelf);
    body->setSpacing(7);
    body->setContentsMargins(0, 0, 0, 0);
    target = new DropPanel;
    target->setObjectName("drop");
    target->setFixedHeight(54);
    auto *drop = new QHBoxLayout(target);
    drop->setContentsMargins(9, 5, 8, 5);
    auto *pic = new QLabel;
    pic->setPixmap(glyph("drop", tint).pixmap(20, 20));
    drop->addWidget(pic);
    targetText = labelOf("拖入文件或粘贴截图", "captionStrong");
    drop->addWidget(targetText, 1);
    auto *add = actionButton("添加", {}, "link");
    auto *paste = actionButton("粘贴", "paste", "link");
    drop->addWidget(add);
    drop->addWidget(paste);
    body->addWidget(target);
    connect(add, &QPushButton::clicked, this, [this] {
        if (!host.busy && !host.dragging) {
            auto selected = QFileDialog::getOpenFileNames(this, "添加本地文件");
            if (!selected.isEmpty()) {
                choosePage(0);
                host.intake(selected, false);
            }
        }
    });
    connect(paste, &QPushButton::clicked, this, [this] {
        if (!host.busy && !host.dragging) {
            choosePage(0);
            host.receive(QApplication::clipboard()->mimeData());
        }
    });
    auto *counts = new QHBoxLayout;
    summary = labelOf("", "caption");
    counts->addWidget(summary, 1);
    auto *all = actionButton("全选", {}, "link");
    archive = actionButton("移至历史", {}, "flat");
    counts->addWidget(archive);
    counts->addWidget(all);
    body->addLayout(counts);
    blank = new QWidget;
    auto *welcome = new QVBoxLayout(blank);
    welcome->setContentsMargins(0, 0, 0, 0);
    welcome->setAlignment(Qt::AlignVCenter);
    auto *hero = new QLabel;
    hero->setPixmap(dropIllustration(103));
    hero->setAlignment(Qt::AlignCenter);
    welcome->addWidget(hero);
    blankTitle = labelOf("分次拖进来，一起带走", "captionStrong");
    blankTitle->setAlignment(Qt::AlignCenter);
    welcome->addWidget(blankTitle);
    body->addWidget(blank, 1);
    items = new FileList(shelf);
    items->setObjectName("edgeFiles");
    connect(items->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { host.thumbTimer.start(); });
    items->setAccessibleName("小窗文件列表");
    items->dragOut = [this] { send(true); };
    body->addWidget(items, 1);
    connect(items, &QListWidget::itemSelectionChanged, this, [this] { syncSelection(); });
    connect(items, &QListWidget::itemDoubleClicked, this, [this] {
        syncSelection();
        host.preview();
    });
    connect(archive, &QPushButton::clicked, this, [this] {
        syncSelection();
        host.archiveSelected(active == 0);
    });
    connect(all, &QPushButton::clicked, this, [this] {
        if (items->selectedItems().size() == items->count())
            items->clearSelection();
        else
            items->selectAll();
    });
    commands = new QWidget;
    auto *line = new QHBoxLayout(commands);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(5);
    auto *convert = actionButton("转换", "switch", "light");
    auto *bitmap = actionButton("复制图片", "photo", "flat");
    auto *exportFile = actionButton("", "folder", "flat");
    exportFile->setToolTip("另存副本到文件夹");
    copy = actionButton("复制文件", "copy", "primary");
    line->addWidget(convert);
    line->addWidget(bitmap);
    line->addWidget(exportFile);
    line->addStretch();
    line->addWidget(copy);
    bitmap->setProperty("bitmap", true);
    body->addWidget(commands);
    connect(convert, &QPushButton::clicked, this, [this] {
        syncSelection();
        host.openPage(1);
        if (placement != Free)
            fold();
    });
    connect(bitmap, &QPushButton::clicked, this, [this] {
        syncSelection();
        host.copyPixels();
    });
    connect(exportFile, &QPushButton::clicked, this, [this] {
        syncSelection();
        host.exportTo();
    });
    connect(copy, &QPushButton::clicked, this, [this] { send(false); });
    pages->addWidget(shelf);
    folders = new LocalBrowser(configFile, false);
    wechat = new LocalBrowser(configFile, true);
    for (auto *page : {folders, wechat}) {
        pages->addWidget(page);
        page->receiveFiles = [this](const auto &files, bool chat) {
            choosePage(0);
            host.browse(files, chat);
        };
    }
    wechat->directoryChanged = [this](const QString &dir) { host.setFolder(dir); };
    hint = labelOf("单击勾选后可整批拖出，双击预览", "hint");
    hint->setWordWrap(true);
    hint->setFixedHeight(35);
    layout->addWidget(hint);
    auto bind = [this](QKeySequence seq, const std::function<void()> &fn) {
        auto *s = new QShortcut(seq, this);
        connect(s, &QShortcut::activated, this, fn);
    };
    bind(Qt::Key_Escape, [this] { fold(); });
    bind(QKeySequence("Ctrl+0"), [this] { fold(); });
    bind(QKeySequence("Ctrl+V"), [this, paste] {
        if (active < 2)
            paste->click();
    });
    bind(QKeySequence("Ctrl+C"), [this] {
        if (active < 2)
            send(false);
    });
    bind(QKeySequence("Ctrl+Shift+C"), [this, bitmap] {
        if (active < 2 && bitmap->isVisible())
            bitmap->click();
    });
    bind(QKeySequence("Ctrl+O"), [this, add] {
        if (active < 2)
            add->click();
    });
    bind(QKeySequence("Ctrl+A"), [this] {
        if (active < 2)
            items->selectAll();
    });
    bind(Qt::Key_Space, [this] {
        if (active < 2) {
            syncSelection();
            host.preview();
        }
    });
    for (int k = 1; k <= 6; ++k)
        bind(QKeySequence("Ctrl+" + QString::number(k)), [this, k] {
            syncSelection();
            host.openPage(k - 1);
            if (placement != Free)
                fold();
        });
}

void EdgePanel::choosePage(int index) {
    if (!panel || index < 0 || index > 3)
        return;
    active = index;
    host.thumbTimer.start();
    tabs->button(index)->setChecked(true);
    pages->setCurrentIndex(index < 2 ? 0 : index - 1);
    folders->cancel();
    wechat->cancel();
    if (index == 2)
        folders->open();
    else if (index == 3)
        wechat->open();
    else
        refresh();
    if (index >= 2)
        hint->hide();
    else {
        hint->show();
        if (!host.busy)
            message(index == 0 ? "勾选文件后可整批拖出，双击预览。" : "历史保留文件，随时可以移回暂存。",
                    "hint");
    }
}
void EdgePanel::showChat(const QString &search) {
    if (!open)
        launch(true);
    choosePage(3);
    if (!search.isEmpty())
        wechat->open(search);
}
void EdgePanel::refresh() {
    update();
    if (!open || !panel || building || active >= 2)
        return;
    building = true;
    const auto selected = host.ids();
    QSet<QString> picks(selected.cbegin(), selected.cend());
    const int scroll = items->verticalScrollBar()->value();
    QSignalBlocker blocked(items);
    items->clear();
    QList<int> indices;
    QHash<QString, int> rank;
    for (int j = 0; j < host.rows.size(); ++j) {
        const auto &f = host.rows[j];
        if (f.history != (active == 1))
            continue;
        indices.append(j);
        if (!rank.contains(f.batch))
            rank.insert(f.batch, rank.size());
    }
    std::stable_sort(indices.begin(), indices.end(), [&](int a, int b) {
        const auto &x = host.rows[a], &y = host.rows[b];
        if (x.pinned != y.pinned)
            return x.pinned;
        return rank.value(x.batch) > rank.value(y.batch);
    });
    QListWidgetItem *first = nullptr;
    for (int j : indices) {
        auto *source = host.list->item(j);
        if (!source)
            continue;
        auto *row = source->clone();
        items->addItem(row);
        if (picks.contains(host.rows[j].id)) {
            row->setSelected(true);
            if (!first)
                first = row;
        }
    }
    const bool empty = items->count() == 0;
    blank->setVisible(empty);
    blankTitle->setText(active ? "还没有移入历史的文件" : "分次拖进来，一起带走");
    items->setVisible(!empty);
    commands->setVisible(!empty);
    archive->setText(active ? "移回暂存" : "移至历史");
    if (first) {
        items->setCurrentItem(first, QItemSelectionModel::NoUpdate);
        items->scrollToItem(first, QAbstractItemView::EnsureVisible);
    } else
        items->verticalScrollBar()->setValue(scroll);
    syncSelection();
    building = false;
    host.thumbTimer.start();
}
void EdgePanel::syncSelection() {
    if (!items || active >= 2 || !open)
        return;
    QStringList selected;
    for (int i = 0; i < items->count(); ++i)
        if (items->item(i)->isSelected())
            selected << items->item(i)->data(Qt::UserRole).toString();
    if (!building && !host.busy && !host.dragging)
        host.select(selected);
    summary->setText(QString("共 %1 项  ·  已选 %2").arg(items->count()).arg(selected.size()));
    commands->setEnabled(!selected.isEmpty() && !host.busy);
    archive->setEnabled(!selected.isEmpty() && !host.busy);
    for (auto *b : commands->findChildren<QPushButton *>())
        if (b->property("bitmap").toBool())
            b->setVisible(selected.size() == 1 && !items->selectedItems().isEmpty() &&
                          Convert::isImage(items->selectedItems().first()->text()));
}
void EdgePanel::send(bool drag) {
    if (active >= 2 || host.busy || host.dragging)
        return;
    syncSelection();
    foldTimer.stop();
    host.sendOut(drag, items);
    if (drag && !geometry().contains(QCursor::pos()))
        hideLater(450, true);
}
void EdgePanel::message(const QString &text, const QString &tone) {
    update();
    if (!open)
        return;
    if (!hint) {
        earlyText = text;
        earlyTone = tone;
        return;
    }
    hint->setObjectName(tone);
    hint->setText(text);
    hint->setToolTip(Qt::convertFromPlainText(text));
    hint->style()->unpolish(hint);
    hint->style()->polish(hint);
    if (pages)
        pages->setEnabled(!host.busy);
}
void EdgePanel::received(bool success) {
    if (!open)
        return;
    if (active < 2 && !host.busy)
        refresh();
    if (success) {
        goodReceipt = true;
        lastDrop.start();
        hideLater(1550);
    } else
        hideLater(3500, true);
}
void EdgePanel::setPending(int count, const QString &text) {
    const bool hadWaiting = waiting > 0;
    waiting = count;
    if (pending) {
        pending->setVisible(count > 0);
        pending->setText(pending->fontMetrics().elidedText(text, Qt::ElideRight, 336));
        pending->setToolTip(Qt::convertFromPlainText(text));
    }
    if (count > 0)
        foldTimer.stop();
    else if (hadWaiting && open && !host.busy)
        hideLater(1550);
    update();
}

void EdgePanel::highlight(bool on) {
    if (!target)
        return;
    targetText->setText(on ? "松开即可暂存" : "拖入文件或粘贴截图");
    target->setProperty("active", on);
    target->update();
    update();
}
void EdgePanel::dragEnterEvent(QDragEnterEvent *e) {
    if (!enabled || host.busy || host.dragging || QApplication::activeModalWidget() ||
        !(e->possibleActions() & Qt::CopyAction) ||
        Transfer::classify(e->mimeData()) == Transfer::Content::Unavailable) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
    inbound = true;
    pressed = moving = false;
    expand(true);
    highlight(true);
}
void EdgePanel::dragMoveEvent(QDragMoveEvent *e) {
    if (inbound && !host.busy && !host.dragging && (e->possibleActions() & Qt::CopyAction)) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    } else
        e->ignore();
}
void EdgePanel::dragLeaveEvent(QDragLeaveEvent *e) {
    inbound = false;
    highlight(false);
    if (!handlingDrop)
        hideLater(220);
    e->accept();
}
void EdgePanel::dropEvent(QDropEvent *e) {
    if (!inbound || handlingDrop || host.dragging || host.busy || !(e->possibleActions() & Qt::CopyAction) ||
        QApplication::activeModalWidget()) {
        e->ignore();
        return;
    }
    inbound = false;
    handlingDrop = true;
    highlight(false);
    const bool ok = host.receive(e->mimeData(), true);
    handlingDrop = false;
    if (!panel) {
        update();
        if (!host.busy)
            QTimer::singleShot(0, this, [this] { finishOpening(); });
    }
    if (ok) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
        if (!host.busy && !waiting)
            received(true);
    } else {
        e->ignore();
        hideLater(3000, true);
    }
}
void EdgePanel::addMenu(QMenu *menu) {
    menu->addAction(enabled && open ? "收起接收条" : "展开接收条", this, [this] { toggle(); });
    auto *options = menu->addMenu("接收条位置");
    for (int i = 0; i <= 3; ++i) {
        auto *a = options->addAction(QStringList{"靠右", "靠左", "靠顶部", "自由悬浮"}.at(i), this,
                                     [this, i] { dock(static_cast<Side>(i)); });
        a->setCheckable(true);
        a->setChecked(placement == i);
    }
    options->addSeparator();
    options->addAction("外观与全屏设置…", this,
                       [this] { settingsDialog(isVisible() ? static_cast<QWidget *>(this) : &host); });
    if (enabled)
        options->addAction("关闭接收条", this, [this] { dismiss(); });
}
void EdgePanel::contextMenuEvent(QContextMenuEvent *e) {
    if (inbound || host.dragging || popped)
        return;
    popped = true;
    foldTimer.stop();
    QMenu menu;
    menu.addAction(glyph("logo"), "打开文件站", this, [this] { host.openPage(0); });
    menu.addAction("微信已下载文件", this, [this] { showChat(); });
    menu.addSeparator();
    addMenu(&menu);
    menu.addSeparator();
    menu.addAction(glyph("heart", "#DC5470"), "打赏支持作者", this, [this] { Support::show(this); });
    menu.addAction("退出 YF box", this, [this] {
        if (host.closeAllowed())
            qApp->exit(0);
    });
    menu.exec(e->globalPos());
    popped = false;
    if (!geometry().contains(QCursor::pos()))
        hideLater(450, true);
}
void EdgePanel::settingsDialog(QWidget *parent) {
    QDialog d(parent);
    d.setWindowTitle("贴边接收条");
    auto *box = new QVBoxLayout(&d);
    box->setContentsMargins(22, 20, 22, 20);
    box->setSpacing(13);
    box->addWidget(labelOf("接收条外观", "title"));
    box->addWidget(labelOf("拖动窄条可换边或移动到另一台显示器。", "hint"));
    auto *form = new QFormLayout;
    form->setVerticalSpacing(10);
    auto *sideBox = new QComboBox;
    sideBox->addItems({"屏幕右侧", "屏幕左侧", "屏幕顶部", "自由悬浮", "关闭接收条"});
    sideBox->setCurrentIndex(enabled ? int(placement) : 4);
    form->addRow("停靠位置", sideBox);
    auto *display = new QComboBox;
    for (auto *s : qApp->screens())
        display->addItem(s->name(), s->name());
    display->setCurrentIndex(qMax(0, display->findData(monitor)));
    form->addRow("显示器", display);
    auto spin = [form](QString label, int value, int lo, int hi, QString suffix) {
        auto *b = new QSpinBox;
        b->setRange(lo, hi);
        b->setValue(value);
        b->setSuffix(suffix);
        form->addRow(label, b);
        return b;
    };
    auto *len = spin("长度", length, 72, 300, " px");
    auto *thick = spin("宽度", breadth, 8, 34, " px");
    auto *alpha = spin("不透明度", opacity, 35, 100, " %");
    auto *color = actionButton(tint.name().toUpper());
    QColor current = tint;
    auto paint = [&] {
        color->setText(current.name().toUpper());
        color->setStyleSheet("QPushButton{background:" + current.name() +
                             ";color:" + (current.lightness() < 160 ? "white" : "#1B304E") + ";}");
    };
    paint();
    connect(color, &QPushButton::clicked, &d, [&] {
        auto c = QColorDialog::getColor(current, &d, "接收条颜色");
        if (c.isValid()) {
            current = c;
            paint();
        }
    });
    form->addRow("颜色", color);
    box->addLayout(form);
    auto *hide = new QCheckBox("全屏应用运行时临时隐藏");
    hide->setChecked(autoHide);
    box->addWidget(hide);
    auto *bar = new QHBoxLayout;
    auto *reset = actionButton("恢复默认", {}, "flat");
    auto *cancel = actionButton("取消");
    auto *saveButton = actionButton("保存", {}, "primary");
    bar->addWidget(reset);
    bar->addStretch();
    bar->addWidget(cancel);
    bar->addWidget(saveButton);
    box->addLayout(bar);
    bool recenter = false;
    connect(reset, &QPushButton::clicked, &d, [&] {
        len->setValue(126);
        thick->setValue(15);
        alpha->setValue(94);
        sideBox->setCurrentIndex(0);
        display->setCurrentIndex(0);
        hide->setChecked(false);
        current = QColor("#2864E8");
        paint();
        recenter = true;
    });
    connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    connect(saveButton, &QPushButton::clicked, &d, &QDialog::accept);
    if (d.exec() != QDialog::Accepted)
        return;
    if (recenter)
        fraction = .5;
    monitor = display->currentData().toString();
    length = len->value();
    breadth = thick->value();
    opacity = alpha->value();
    tint = current;
    autoHide = hide->isChecked();
    if (sideBox->currentIndex() == 4)
        dismiss();
    else {
        dock(static_cast<Side>(sideBox->currentIndex()));
        makeVisible();
        fullScreenCheck();
    }
}
