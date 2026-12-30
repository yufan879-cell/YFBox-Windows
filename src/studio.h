#pragma once
#include "visual.h"
#include "pipeline.h"
#include "shelf.h"

class Window;
class Studio final : public QWidget {
  public:
    explicit Studio(Window &window, QWidget *station);
    void open(int index);
    void updateSelection();
    void reflect(const QString &message, const QString &tone);
    void taskState();
    void progress(int percent);
    void adjust();
    void settings();
    void listCopies();
    void stationMenu(QPoint at);
    void filterRows(bool clear = false);
    void showBrowser(bool chat);
    void runPreset(const QString &name);
    void filterForSelected();
    void verifyComponents();
    void refreshEngines();
    bool onStation() const;

  private:
    Window &host;
    QFrame *rail;
    QWidget *brandText;
    QLabel *stamp;
    QList<QPushButton *> nav;
    QPushButton *prefs, *support;
    QStringList pages;
    QStackedWidget *stack;
    QWidget *bar;
    QLabel *barLabel;
    QProgressBar *meter;
    QPushButton *stop;
    QWidget *sheet = nullptr;
    QLabel *engineLabel = nullptr;
    QPushButton *mediaButton = nullptr;
    void getMedia();
    bool compact = false, updating = false;
    int index = 0;
    QLineEdit *search;
    QComboBox *filter;
    QPushButton *more, *editor;
    struct Transform {
        QComboBox *group = nullptr, *op = nullptr;
        QListWidget *files = nullptr;
        QWidget *empty = nullptr;
        QLabel *how = nullptr, *note = nullptr, *selected = nullptr;
        QLineEdit *name = nullptr, *range = nullptr;
        QSpinBox *edge = nullptr, *quality = nullptr, *crf = nullptr, *dpi = nullptr, *seconds = nullptr,
                 *start = nullptr, *kbps = nullptr;
        QComboBox *rotate = nullptr;
        QCheckBox *number = nullptr, *white = nullptr, *trim = nullptr, *deskew = nullptr,
                  *horizontal = nullptr;
        QPushButton *run = nullptr;
        QList<QPair<QWidget *, QStringList>> fields;
        QString preferred;
    } tx;
    struct Flows {
        QList<Pipeline::Flow> entries;
        QListWidget *list = nullptr;
        QLabel *detail = nullptr, *selection = nullptr, *name = nullptr, *outline = nullptr;
        QPushButton *run = nullptr, *deleteFlow = nullptr, *pin = nullptr;
    } flows;
    struct Copies {
        FileList *list = nullptr;
        QLabel *summary = nullptr;
        QComboBox *filter = nullptr, *hours = nullptr;
    } copies;
    void buildPage(int page);
    void conversion(QVBoxLayout *layout);
    void listActions();
    void actionChanged();
    void refreshFiles();
    void runAction();
    void useAction(const QString &op);
    void workflows(QVBoxLayout *layout);
    void showFlow();
    void fillFlows();
    void editFlow(Pipeline::Flow source);
    void saveCustom(Pipeline::Flow flow);
    void runFlow(const Pipeline::Flow &flow);
    void exportFlow();
    void importFlow();
    void temporary(QVBoxLayout *layout);
    void cache(QVBoxLayout *layout);
    void components(QVBoxLayout *layout);
    QWidget *card(const QString &name = {});
    QVBoxLayout *column(QWidget *parent);
    QPushButton *button(QBoxLayout *layout, QString title, QString icon, QString style,
                        std::function<void()> action);
    void info(QVBoxLayout *layout, QString title, QString subtitle, QString glyphName, QString label,
              std::function<void()> action);
};
