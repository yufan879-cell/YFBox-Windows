#pragma once
#include "visual.h"
class Window;
class LocalBrowser;

class EdgePanel final : public QWidget {
  public:
    enum Side { Right, Left, Top, Free };
    explicit EdgePanel(Window &owner);
    ~EdgePanel() override;
    void launch(bool open);
    void dismiss();
    void toggle();
    void dock(Side side);
    void expand(bool fromDrag);
    void fold();
    void finishOpening();
    void refresh();
    void message(const QString &text, const QString &tone);
    void received(bool success);
    void settingsDialog(QWidget *parent);
    void showChat(const QString &search = {});
    void setPending(int count, const QString &message);
    FileList *visibleFiles() const { return open && active < 2 && isVisible() ? items : nullptr; }
    bool isExpanded() const { return open; }
    bool isEnabledByUser() const { return enabled; }
    Side side() const { return placement; }
    static QRect frame(QRect available, Side style, double fraction, int length, int width, bool expanded,
                       QPoint freeCorner);
    void addMenu(QMenu *menu);

  protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *) override;

  private:
    Window &host;
    QString configFile;
    QString earlyText, earlyTone;
    Side placement = Right;
    QString monitor;
    double fraction = .5;
    int length = 126, breadth = 15, opacity = 94;
    QColor tint{"#2864E8"};
    QPoint corner, downAt, original;
    bool enabled = true, open = false, hovering = false, inbound = false;
    bool pressed = false, moving = false, popped = false, stay = false, autoHide = false, suppressed = false;
    bool building = false, handlingDrop = false, outsideOnly = false, goodReceipt = false;
    int waiting = 0;
    QTimer foldTimer, fullscreenTimer;
    QElapsedTimer lastDrop;
    QWidget *panel = nullptr, *blank = nullptr, *commands = nullptr;
    QStackedWidget *pages = nullptr;
    QButtonGroup *tabs = nullptr;
    QFrame *target = nullptr;
    FileList *items = nullptr;
    QLabel *hint = nullptr, *summary = nullptr, *targetText = nullptr, *blankTitle = nullptr;
    QPushButton *archive = nullptr, *copy = nullptr, *pin = nullptr, *pending = nullptr;
    LocalBrowser *wechat = nullptr, *folders = nullptr;
    QPropertyAnimation *slide = nullptr;
    int active = 0;
    void prepare();
    void choosePage(int index);
    void syncSelection();
    void send(bool drag);
    void save();
    void position(bool slideIn = false);
    void hideLater(int delay, bool requireOutside = false);
    void makeVisible();
    void highlight(bool active);
    void updateScreen();
    void watchScreen(QScreen *screen);
    void fullScreenCheck();
    void stickTo(QPoint point);
    QScreen *preferredScreen() const;
};
