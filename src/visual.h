#pragma once
#include <functional>
#include <QtWidgets>
QIcon glyph(const QString &name, QColor ink = QColor("#526580"));
QPushButton *actionButton(const QString &title, const QString &icon = {}, const QString &styleName = "light");
QLabel *labelOf(QString text, QString name = "caption");
QString prettySize(qint64 bytes);
void prepareAppearance(QApplication &app);
QPixmap dropIllustration(int width);
class DropPanel final : public QFrame {
  public:
    using QFrame::QFrame;
    void paintEvent(QPaintEvent *event) override;
};
class FileList final : public QListWidget {
  public:
    explicit FileList(QWidget *parent);
    std::function<void()> dragOut;
    void startDrag(Qt::DropActions) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

  private:
    bool checkboxPress = false;
    QPersistentModelIndex selectionAnchor;
};
