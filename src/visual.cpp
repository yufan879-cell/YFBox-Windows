#include "visual.h"

QIcon glyph(const QString &name, QColor ink) {
    if (name == "logo") {
        static const auto icon = [] {
            Q_INIT_RESOURCE(yfbrand);
            return QIcon(":/brand/logo.png");
        }();
        return icon;
    }
    const int size = 96;
    QPixmap pix(size, size);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    p.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](int x, int y, int a, int b) { p.drawLine(x, y, a, b); };
    auto arrow = [&] {
        line(12, 4, 12, 13);
        line(8, 9, 12, 13);
        line(16, 9, 12, 13);
    };
    if (name == "drop") {
        arrow();
        line(3, 12, 3, 19);
        line(3, 19, 21, 19);
        line(21, 19, 21, 12);
    } else if (name == "station") {
        p.drawRoundedRect(QRectF(3, 8, 18, 12), 2, 2);
        line(6, 4, 18, 4);
        line(8, 12, 16, 12);
    } else if (name == "flow") {
        p.drawRoundedRect(QRectF(3, 3, 7, 6), 1.7, 1.7);
        p.drawRoundedRect(QRectF(14, 15, 7, 6), 1.7, 1.7);
        line(10, 6, 17, 6);
        line(17, 6, 17, 12);
        line(6, 12, 6, 18);
        line(6, 18, 11, 18);
        line(14, 10, 17, 13);
        line(17, 13, 20, 10);
    } else if (name == "history") {
        p.drawArc(QRectF(3, 3, 18, 18), 146 * 16, -304 * 16);
        line(3, 4, 3, 9);
        line(3, 9, 8, 9);
        line(12, 7, 12, 12);
        line(12, 12, 16, 14);
    } else if (name == "parts") {
        for (int x : {3, 14})
            for (int y : {3, 14})
                p.drawRoundedRect(QRectF(x, y, 7, 7), 1.7, 1.7);
    } else if (name == "settings") {
        p.drawEllipse(QPointF(12, 12), 7, 7);
        p.drawEllipse(QPointF(12, 12), 2.6, 2.6);
        p.translate(12, 12);
        for (int j = 0; j < 8; ++j) {
            p.drawLine(QPointF(0, 7), QPointF(0, 9.5));
            p.rotate(45);
        }
    } else if (name == "chat") {
        p.drawRoundedRect(QRectF(3, 4, 18, 14), 6, 6);
        line(6, 17, 5, 21);
        line(5, 21, 10, 18);
        p.setPen(QPen(ink, 2.35, Qt::SolidLine, Qt::RoundCap));
        p.drawPoint(9, 11);
        p.drawPoint(15, 11);
    } else if (name == "star") {
        QPainterPath star;
        star.moveTo(12, 2);
        star.lineTo(15, 8);
        star.lineTo(22, 9);
        star.lineTo(17, 14);
        star.lineTo(18, 21);
        star.lineTo(12, 18);
        star.lineTo(6, 21);
        star.lineTo(7, 14);
        star.lineTo(2, 9);
        star.lineTo(9, 8);
        star.closeSubpath();
        p.drawPath(star);
    } else if (name == "play") {
        p.drawPolygon(QPolygon{{6, 4}, {20, 12}, {6, 20}});
    } else if (name == "plus") {
        line(4, 12, 20, 12);
        line(12, 4, 12, 20);
    } else if (name == "edge") {
        p.drawRoundedRect(QRectF(2, 4, 20, 16), 3, 3);
        line(16, 5, 16, 19);
        line(19, 10, 19, 14);
    } else if (name == "done") {
        p.drawEllipse(QPointF(12, 12), 9, 9);
        line(8, 12, 11, 15);
        line(11, 15, 16, 9);
    } else if (name == "fold") {
        line(5, 9, 12, 16);
        line(12, 16, 19, 9);
    } else if (name == "switch") {
        line(3, 7, 20, 7);
        line(16, 3, 20, 7);
        line(16, 11, 20, 7);
        line(4, 17, 21, 17);
        line(4, 17, 8, 13);
        line(4, 17, 8, 21);
    } else if (name == "natural") {
        line(5, 4, 5, 20);
        line(2, 17, 5, 20);
        line(5, 20, 8, 17);
        line(11, 5, 17, 5);
        line(11, 12, 19, 12);
        line(11, 19, 22, 19);
    } else if (name == "clean") {
        p.drawLine(QPointF(19.5, 2.5), QPointF(12, 10));
        QPainterPath brush;
        brush.moveTo(9, 9);
        brush.lineTo(15, 15);
        brush.quadTo(14, 19, 11, 21);
        brush.quadTo(6, 21, 2, 17);
        brush.quadTo(7, 15, 9, 9);
        p.drawPath(brush);
        line(7, 13, 12, 18);
        line(17, 20, 21, 20);
        line(5, 3, 5, 7);
        line(3, 5, 7, 5);
    } else if (name == "edit") {
        p.drawPolygon(QPolygon({{4, 16}, {16, 4}, {20, 8}, {8, 20}, {3, 21}}));
        line(13, 7, 17, 11);
        line(13, 20, 21, 20);
    } else if (name == "paste") {
        p.drawRoundedRect(QRectF(5, 5, 14, 16), 2, 2);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(9, 2, 6, 5), 1, 1);
        line(9, 12, 15, 12);
        line(9, 16, 13, 16);
    } else if (name == "photo") {
        p.drawRoundedRect(QRect(3, 4, 18, 16), 3, 3);
        p.drawEllipse(QPointF(9, 10), 1.5, 1.5);
        line(4, 18, 10, 13);
        line(10, 13, 13, 16);
        line(13, 16, 18, 11);
        line(18, 11, 21, 14);
    } else if (name == "doc") {
        p.drawPolygon(QPolygon({{5, 3}, {14, 3}, {19, 8}, {19, 21}, {5, 21}}));
        line(14, 3, 14, 8);
        line(14, 8, 19, 8);
        line(9, 12, 15, 12);
        line(9, 16, 14, 16);
    } else if (name == "more") {
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (int x : {5, 12, 19})
            p.drawEllipse(QPointF(x, 12), 1.8, 1.8);
    } else if (name == "heart") {
        QPainterPath h;
        h.moveTo(12, 20);
        h.cubicTo(8, 17, 2, 13, 2, 8);
        h.cubicTo(2, 2, 9, 1, 12, 6);
        h.cubicTo(15, 1, 22, 2, 22, 8);
        h.cubicTo(22, 13, 16, 17, 12, 20);
        p.drawPath(h);
    } else if (name == "copy") {
        p.drawRoundedRect(QRect(8, 8, 13, 13), 2, 2);
        line(4, 15, 3, 15);
        line(3, 15, 3, 3);
        line(3, 3, 15, 3);
        line(15, 3, 15, 5);
    } else if (name == "up" || name == "down") {
        if (name == "down") {
            p.translate(24, 24);
            p.rotate(180);
        }
        line(12, 20, 12, 4);
        line(5, 11, 12, 4);
        line(19, 11, 12, 4);
    } else if (name == "mini") {
        p.drawRoundedRect(QRect(2, 4, 20, 16), 3, 3);
        p.fillRect(QRect(11, 11, 8, 6), ink);
    } else if (name == "folder") {
        p.drawPolygon(QPolygon({{2, 5}, {10, 5}, {12, 8}, {22, 8}, {22, 20}, {2, 20}}));
    } else if (name == "bin") {
        line(3, 6, 21, 6);
        line(9, 3, 15, 3);
        line(5, 6, 6, 21);
        line(6, 21, 18, 21);
        line(18, 21, 19, 6);
        line(10, 10, 10, 17);
        line(14, 10, 14, 17);
    } else if (name == "pin") {
        line(7, 3, 17, 3);
        line(8, 3, 8, 10);
        line(16, 3, 16, 10);
        line(8, 10, 4, 15);
        line(16, 10, 20, 15);
        line(4, 15, 20, 15);
        line(12, 15, 12, 22);
    }
    p.end();
    return QIcon(pix);
}

QPixmap dropIllustration(int width) {
    QPixmap pix(width * 3, qRound(width * 2.1));
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(width * 3 / 100., width * 3 / 100.);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(50, 90, 210, 21));
    p.drawEllipse(QRectF(12, 58, 76, 8));
    p.setBrush(QColor("#9ABAFE"));
    QPainterPath back;
    back.moveTo(17, 51);
    back.lineTo(15, 18);
    back.quadTo(15, 14, 20, 14);
    back.lineTo(37, 14);
    back.lineTo(43, 20);
    back.lineTo(79, 20);
    back.quadTo(86, 20, 85, 26);
    back.lineTo(82, 53);
    back.closeSubpath();
    p.drawPath(back);
    auto card = [&](int x, int y, int a, QColor color) {
        p.save();
        p.translate(x, y);
        p.rotate(a);
        p.setPen(QPen(QColor("#C2D4F9"), .9));
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(-15, -20, 30, 40), 3, 3);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(-10, -14, 12, 4), 1.5, 1.5);
        p.setBrush(QColor("#D6E3FF"));
        for (int i = 0; i < 3; ++i)
            p.drawRoundedRect(QRectF(-10, -6 + 5 * i, 20, 2.6), 1, 1);
        p.restore();
    };
    card(39, 29, -11, QColor("#50CAB8"));
    card(61, 26, 11, QColor("#FFBE63"));
    QLinearGradient gradient(50, 30, 50, 61);
    gradient.setColorAt(0, "#6696FF");
    gradient.setColorAt(1, "#2B60E6");
    p.setBrush(gradient);
    QPainterPath front;
    front.moveTo(14, 34);
    front.quadTo(13, 30, 18, 30);
    front.lineTo(82, 30);
    front.quadTo(87, 30, 86, 34);
    front.lineTo(81, 56);
    front.quadTo(80, 60, 75, 60);
    front.lineTo(25, 60);
    front.quadTo(20, 60, 19, 56);
    front.closeSubpath();
    p.drawPath(front);
    p.setPen(QPen(Qt::white, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(50, 37, 50, 52);
    p.drawLine(44, 46, 50, 52);
    p.drawLine(50, 52, 56, 46);
    for (QPoint c : {QPoint(8, 21), QPoint(90, 12), QPoint(91, 46)}) {
        p.setPen(QPen(QColor("#85AAFB"), 1.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c - QPoint(0, 3), c + QPoint(0, 3));
        p.drawLine(c - QPoint(3, 0), c + QPoint(3, 0));
    }
    pix.setDevicePixelRatio(3);
    return pix;
}

void DropPanel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool active = property("active").toBool();
    auto bounds = QRectF(rect()).adjusted(1, 1, -1, -1);
    QLinearGradient wash(0, 0, width(), height());
    wash.setColorAt(0, active ? "#DEEAFF" : "#F1F6FF");
    wash.setColorAt(1, active ? "#E0E5FF" : "#F4F6FF");
    QPen pen(active ? QColor("#2F63E9") : QColor("#A6BEF6"), active ? 2. : 1.);
    if (!active)
        pen.setDashPattern({4, 4});
    p.setPen(pen);
    p.setBrush(wash);
    p.drawRoundedRect(bounds, 15, 15);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(90, 130, 221, 40));
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j) {
            p.drawEllipse(QPointF(17 + 10 * i, height() - 17 - 10 * j), 1, 1);
            p.drawEllipse(QPointF(width() - 17 - 10 * i, 17 + 10 * j), 1, 1);
        }
}

QPushButton *actionButton(const QString &title, const QString &icon, const QString &styleName) {
    auto *b = new QPushButton(title);
    b->setObjectName(styleName);
    if (!icon.isEmpty())
        b->setIcon(glyph(icon, styleName == "primary" ? "#FFFFFF" : icon == "heart" ? "#DC5470" : "#49627A"));
    b->setCursor(Qt::PointingHandCursor);
    b->setIconSize(QSize(16, 16));
    b->setAutoDefault(false);
    return b;
}

QLabel *labelOf(QString text, QString name) {
    auto *l = new QLabel(text);
    l->setObjectName(name);
    l->setTextFormat(Qt::PlainText);
    return l;
}

QString prettySize(qint64 bytes) {
    if (bytes < 1024)
        return QString::number(bytes) + " B";
    const QStringList units{"KiB", "MiB", "GiB", "TiB"};
    double n = double(bytes);
    for (const auto &unit : units) {
        n /= 1024;
        if (n < 1024 || unit == units.last())
            return QString::number(n, 'f', n < 10 ? 1 : 0) + " " + unit;
    }
    return {};
}

void prepareAppearance(QApplication &app) {
    app.setStyle("Fusion");
    QFont f;
#ifdef Q_OS_WIN
    f.setFamilies({"Microsoft YaHei UI", "Segoe UI"});
#elif defined(Q_OS_MACOS)
    f.setFamily("PingFang SC");
#endif
    f.setPixelSize(14);
    app.setFont(f);
    app.setWindowIcon(glyph("logo"));
    QPalette pal = app.style()->standardPalette();
    pal.setColor(QPalette::Window, QColor("#FFFFFF"));
    pal.setColor(QPalette::WindowText, QColor("#192840"));
    pal.setColor(QPalette::Text, QColor("#192840"));
    pal.setColor(QPalette::Base, Qt::white);
    pal.setColor(QPalette::ButtonText, QColor("#192840"));
    pal.setColor(QPalette::Button, QColor("#F4F6FA"));
    app.setPalette(pal);
    app.setStyleSheet(R"(
        QWidget#surface, QWidget#studio, QWidget#sheet, QStackedWidget#body, QDialog {background:white;}
        QFrame#rail {background:#F4F7FC;border:0;border-right:1px solid #E7EDF6;}
        QFrame#card {background:#F8FAFE;border:1px solid #E5ECF7;border-radius:13px;}
        QFrame#whiteCard {background:#FFFFFF;border:1px solid #E5EBF6;border-radius:13px;}
        QFrame#infoCard {background:#F1F6FF;border:1px solid #DCE8FF;border-radius:13px;}
        QLabel#pageTitle {font-size:23px;font-weight:700;color:#152743;}
        QLabel#eyebrow {font-size:12px;font-weight:600;color:#7C8DA8;}
        QLabel#green {font-size:12px;font-weight:600;color:#067864;background:#E6F7F1;border-radius:6px;padding:4px 9px;}
        QLabel#blueTag {font-size:12px;color:#2558D9;background:#EAF0FF;border-radius:6px;padding:4px 8px;}
        QPushButton#nav {text-align:left;border:none;background:transparent;color:#475C79;
            padding:9px 13px;font-size:14px;min-height:22px;font-weight:500;border-radius:9px;}
        QPushButton#edgeSupport {padding:4px 7px;border:1px solid #F9DCE4;}
        QPushButton#edgeSupport,QPushButton#nav[donate=true],QPushButton#supportLink {
            background:#FFF0F4;color:#AC3255;font-weight:600;}
        QPushButton#supportLink {min-height:28px;border:1px solid #F8D5DF;font-size:14px;}
        QPushButton#edgeSupport:hover,QPushButton#nav[donate=true]:hover,QPushButton#supportLink:hover {
            background:#FFDFE8;color:#902141;}
        QPushButton#nav:hover {background:#EAF0FC;color:#1B51CF;}
        QPushButton#nav:checked {background:#DEE9FF;color:#134CBE;font-weight:600;}
        QPushButton#nav[narrow=true]{text-align:center;padding:9px 5px;}
        QPushButton#small {font-size:12px;background:white;border:1px solid #DDE5F1;padding:3px 8px;}
        QPushButton#small:hover{background:#F1F5FC;color:#1746C6;}
        QSpinBox {border:1px solid #CEDAED;border-radius:6px;min-height:19px;padding:6px 9px;color:#203653;background:white;}
        QCheckBox {padding:3px 0;}
        QToolTip {color:#FFFFFF;background:#243959;border:0;padding:5px;}
        QScrollArea {border:0;background:white;}
        QScrollArea > QWidget > QWidget {background:white;}
        QScrollArea > QWidget {background:white;}
        QLabel {background:transparent;color:#15263E;}
        QLabel#brand {font-size:20px;font-weight:700;}
        QLabel#subbrand {font-family:Arial; font-size:14px;font-weight:600;color:#8594AC;}
        QLabel#caption {color:#637691;font-size:13px;}
        QLabel#captionStrong {color:#213451;font-size:14px;font-weight:600;}
        QLabel#hint {color:#526989;font-size:12px;}
        QLabel#dropTitle {color:#2155CE;font-size:16px;font-weight:600;}
        QLabel#title {font-size:16px;font-weight:600;}
        QPushButton {border:1px solid #DCE3EC; border-radius:8px; background:white;
            padding:6px 12px;color:#324866; font-size:13px; min-height:18px;}
        QPushButton#flat {border:1px solid transparent;background:transparent;padding:4px 6px;}
        QPushButton#link {border:1px solid transparent;background:transparent;padding:4px 6px;color:#285CCA;}
        QPushButton#light {background:#F5F7FB;border:1px solid transparent;}
        QPushButton#accent {background:#E7EEFF; color:#214FBE;border-color:transparent;font-weight:600;}
        QPushButton#primary {background:#2558D9;color:white;border:1px solid #2558D9;
            font-size:14px;min-height:26px;font-weight:600;}
        QPushButton#primary:hover {background:#1C47AF;}
        QPushButton:hover,QPushButton#light:hover,QPushButton#flat:hover,QPushButton#link:hover,
        QPushButton#flat:checked,QPushButton#accent:hover {background:#E3EBFF;color:#204BC0;}
        QPushButton:focus {border:1px solid #87A6F2;}
        QPushButton:disabled,QPushButton#flat:disabled,QPushButton#link:disabled,QPushButton#primary:disabled,
        QPushButton#accent:disabled {background:#F4F6FA;color:#9DA9BC; border-color:transparent;}
        QFrame#drop {border:none;background:transparent;}
        QFrame#cachePanel {background:#F6F8FE;border:1px solid #E7EBF5;border-radius:12px;}
        QCheckBox {spacing:8px;font-weight:600;color:#1C2D47;}
        QCheckBox:disabled {color:#687B96;}
        QCheckBox::indicator {width:16px;height:16px;}
        QLabel#success {font-size:12px;color:#087B68;}
        QLabel#attention {font-size:12px;color:#AD452A;}
        QLabel#emptyHeading {font-size:18px;font-weight:600;color:#1F3353;}
        QLabel#emptyDetail {font-size:13px;color:#596E8F;}
        QProgressBar {border:none;height:4px;max-height:4px;background:#E9EFFC;border-radius:2px;}
        QProgressBar::chunk {background:#356DF2;border-radius:2px;}
        QFrame#mini {background:white;border:1px solid #B1C9FF;border-radius:12px;}
        QFrame#mini[active=true] {background:#E0ECFF;border-color:#386FE7;}
        QMenu {border:1px solid #DCE4F3;background:white;padding:5px;}
        QMenu::item {color:#243B59;padding:8px 20px 8px 14px;border-radius:5px;}
        QMenu::item:disabled {color:#8E9DB5;}
        QMenu::item:selected {background:#E6EFFF;color:#2156CA;}
        QMenu::separator {height:1px;background:#E7EDF7;margin:4px 8px;}
        QLineEdit, QComboBox, QPlainTextEdit {border:1px solid #C9D6EC; border-radius:6px; padding:6px;background:white;color:#1F365B;}
        QLineEdit:focus, QComboBox:focus {border-color:#3668DF;}
        QComboBox::drop-down {border: none; width: 24px;}
        QPushButton#quick {border:1px solid #DFE7F7;padding:9px 10px;border-radius:10px;background:white;font-weight:600;}
        QPushButton#quick:hover {background:#F2F6FF;border-color:#B8CEFF;}
        QPushButton#danger {border:1px solid transparent;color:#B43D49;background:#FFF1F2;}
        QPushButton#danger:hover {background:#FFDDE3;}
        QListWidget {outline:0;border:0; background:white;}
        QFrame#rule {background:#E7ECF4;max-height:1px;}
        QScrollBar:vertical {background:white; width:7px;}
        QScrollBar::handle:vertical {background:#D9E1ED;border-radius:3px;min-height:25px;}
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0px;}
    )");
}

class FileDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {140, 62}; }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &idx) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool picked = o.state.testFlag(QStyle::State_Selected);
        auto r = o.rect.adjusted(0, 2, -2, -2);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(picked                                      ? "#EDF3FF"
                           : o.state.testFlag(QStyle::State_MouseOver) ? "#F6F8FC"
                                                                       : "#FFFFFF"));
        p->drawRoundedRect(r, 9, 9);
        p->translate(r.left(), r.top());
        int mid = r.height() / 2;
        p->setPen(QPen(QColor(picked ? "#275DD9" : "#B9C7D9"), 1.3));
        p->setBrush(QColor(picked ? "#275DD9" : "white"));
        p->drawRoundedRect(QRect(9, mid - 8, 16, 16), 4, 4);
        if (picked) {
            p->setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(13, mid, 16, mid + 3);
            p->drawLine(16, mid + 3, 22, mid - 4);
        }
        QString name = idx.data().toString();
        QString ext = QFileInfo(name).suffix().toUpper();
        bool photo = QStringList{"JPG", "JPEG", "PNG", "BMP", "WEBP"}.contains(ext);
        QColor tint(ext == "PDF"    ? "#D34647"
                    : ext == "XLSX" ? "#168260"
                    : ext == "PPTX" ? "#D4622E"
                    : photo         ? "#087C80"
                                    : "#3562C7");
        QFont f = o.font;
        f.setBold(true);
        f.setPixelSize(10);
        p->setFont(f);
        const auto thumbnail = idx.data(Qt::DecorationRole).value<QImage>();
        if (!thumbnail.isNull()) {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor("#FFFFFF"));
            p->drawRoundedRect(38, mid - 22, 43, 44, 6, 6);
            QSizeF scaled = thumbnail.size().scaled(QSize(40, 41), Qt::KeepAspectRatio);
            const QRectF area(QPointF(59.5 - scaled.width() / 2, mid - scaled.height() / 2), scaled);
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawImage(area, thumbnail);
            p->setPen(QPen(QColor(125, 149, 189, 75), .9));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(38, mid - 22, 43, 44, 6, 6);
        } else {
            QColor bg = tint;
            bg.setAlpha(27);
            p->setPen(Qt::NoPen);
            p->setBrush(bg);
            QPainterPath file;
            file.moveTo(46, mid - 21);
            file.lineTo(68, mid - 21);
            file.lineTo(78, mid - 11);
            file.lineTo(78, mid + 16);
            file.quadTo(78, mid + 21, 73, mid + 21);
            file.lineTo(46, mid + 21);
            file.quadTo(41, mid + 21, 41, mid + 16);
            file.lineTo(41, mid - 16);
            file.quadTo(41, mid - 21, 46, mid - 21);
            file.closeSubpath();
            p->drawPath(file);
            QColor fold = tint;
            fold.setAlpha(75);
            p->setBrush(fold);
            p->drawPolygon(QPolygon({{68, mid - 21}, {68, mid - 11}, {78, mid - 11}}));
            p->setPen(tint);
            p->drawText(QRect(39, mid - 5, 41, 19), Qt::AlignCenter,
                        ext.isEmpty() || ext.size() > 4 ? "FILE" : ext);
        }
        p->setPen(QColor("#172943"));
        f.setPixelSize(14);
        f.setWeight(QFont::DemiBold);
        p->setFont(f);
        const int width = r.width() - 125;
        p->drawText(QRect(94, mid - 21, width, 22), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(name, Qt::ElideMiddle, width));
        f.setWeight(QFont::Normal);
        f.setPixelSize(12);
        p->setFont(f);
        p->setPen(QColor(idx.data(Qt::UserRole + 2).toString() == "result" ? "#077964" : "#607590"));
        p->drawText(QRect(94, mid + 2, width, 19), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(idx.data(Qt::UserRole + 1).toString(), Qt::ElideRight, width));
        p->setPen(Qt::NoPen);
        p->setBrush(QColor("#98ABC4"));
        for (int x : {r.width() - 20, r.width() - 15})
            for (int y : {mid - 5, mid, mid + 5})
                p->drawEllipse(QPointF(x, y), 1.3, 1.3);
        p->restore();
    }
};

FileList::FileList(QWidget *parent) : QListWidget(parent) {
    setItemDelegate(new FileDelegate(this));
    setMouseTracking(true);
    setSelectionMode(ExtendedSelection);
    setDragDropMode(DragOnly);
    setDragEnabled(true);
    setDefaultDropAction(Qt::CopyAction);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(ScrollPerPixel);
    setUniformItemSizes(true);
}
void FileList::startDrag(Qt::DropActions) {
    if (dragOut)
        dragOut();
}
void FileList::mousePressEvent(QMouseEvent *e) {
    checkboxPress = false;
    const auto index = indexAt(e->position().toPoint());
    if (e->button() == Qt::LeftButton && index.isValid()) {
        if (!e->modifiers().testFlag(Qt::ShiftModifier))
            selectionAnchor = index;
        else {
            const int other = selectionAnchor.isValid() ? selectionAnchor.row() : qMax(0, currentRow());
            const auto first = model()->index(qMin(other, index.row()), 0);
            const auto last = model()->index(qMax(other, index.row()), 0);
            const auto flags = e->modifiers().testFlag(Qt::ControlModifier)
                                   ? QItemSelectionModel::Select
                                   : QItemSelectionModel::ClearAndSelect;
            selectionModel()->select(QItemSelection(first, last), flags);
            selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
            checkboxPress = true;
            e->accept();
            return;
        }
    }
    if (e->button() == Qt::LeftButton && e->position().x() < 33 &&
        !e->modifiers().testFlag(Qt::ShiftModifier)) {
        if (auto *entry = itemAt(e->position().toPoint())) {
            checkboxPress = true;
            entry->setSelected(!entry->isSelected());
            setCurrentItem(entry, QItemSelectionModel::NoUpdate);
            e->accept();
            return;
        }
    }
    QListWidget::mousePressEvent(e);
}
void FileList::mouseReleaseEvent(QMouseEvent *e) {
    if (checkboxPress && e->button() == Qt::LeftButton) {
        checkboxPress = false;
        e->accept();
        return;
    }
    QListWidget::mouseReleaseEvent(e);
}
