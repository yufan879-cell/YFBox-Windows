#pragma once
#include <QtWidgets>
// Explicit arrows remain legible on Fusion with high-DPI scaling.
class NumberBox final : public QSpinBox {
  public:
    using QSpinBox::QSpinBox;

  protected:
    void paintEvent(QPaintEvent *event) override {
        QSpinBox::paintEvent(event);
        QStyleOptionSpinBox opt;
        initStyleOption(&opt);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        for (bool up : {true, false}) {
            const auto which = up ? QStyle::SC_SpinBoxUp : QStyle::SC_SpinBoxDown;
            const auto area = style()->subControlRect(QStyle::CC_SpinBox, &opt, which, this);
            const bool available = isEnabled() && (up ? value() < maximum() : value() > minimum());
            p.fillRect(area, available && area.contains(mapFromGlobal(QCursor::pos())) ? QColor("#DDE9FF")
                                                                                       : QColor("#F1F5FC"));
            p.setPen(QPen(available ? QColor("#49678E") : QColor("#BAC7D9"), 1.5, Qt::SolidLine, Qt::RoundCap,
                          Qt::RoundJoin));
            const auto center = area.center();
            const int d = up ? 1 : -1;
            const QPoint points[]{center + QPoint(-3, d), center + QPoint(0, -2 * d), center + QPoint(3, d)};
            p.drawPolyline(points, 3);
        }
    }
};
class ChoiceBox final : public QComboBox {
  public:
    using QComboBox::QComboBox;

  protected:
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(isEnabled() ? QColor("#46618B") : QColor("#BFC9DC"), 1.6, Qt::SolidLine, Qt::RoundCap,
                      Qt::RoundJoin));
        const QPoint c(width() - 14, height() / 2);
        const QPoint points[]{c + QPoint(-4, -2), c + QPoint(0, 2), c + QPoint(4, -2)};
        p.drawPolyline(points, 3);
    }
};
