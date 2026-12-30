#pragma once
#include <QFutureWatcher>
#include "shelf.h"
#include "visual.h"
#include "inbox.h"
#include "streams.h"
#include "chatassist.h"
class EdgePanel;
class LocalBrowser;
class Studio;
#include "pipeline.h"
#include <functional>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

class Window final : public QWidget {
  public:
    explicit Window(Shelf &shelf, bool useTray = true, bool lazy = false);
    ~Window() override;
    bool receive(const QMimeData *data, bool released = false);
    void addFiles(QStringList files, const QString &followUp = {}, bool fromDrop = false,
                  const QString &kind = {});
    void transform(const QString &operation, const QString &name = {});
    bool isWorking() const { return busy; }
    QStringList ids(bool selectedOnly = true) const;
    void refresh(const QStringList &selection = {});
    void reveal();
    void showMini() { setMini(true); }
    void naturalOrder();
    void openPage(int index);
    void launch(bool main, bool bar = false);
    void showEdge(bool expand);
    EdgePanel *edgePanel() const { return edge; }
    QString preferences() const;
    void showWaiting();

  protected:
#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
    void showEvent(QShowEvent *event) override;
#endif
    bool eventFilter(QObject *, QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void resizeEvent(QResizeEvent *) override;

  private:
    friend class EdgePanel;
    friend class Studio;
    Studio *studio = nullptr;
    std::shared_ptr<std::atomic_bool> cancelTask;
    QTimer expiryTimer;
    int retentionHours = 0;
    QWidget *filterLine = nullptr;
    void applyJob(const QString &key, const QJsonObject &opts, const QStringList &inputIds,
                  const Pipeline::Flow &flow = {});
    void launchFlow(const Pipeline::Flow &flow);
    void expireCopies();
    void openBrowser(bool chat);
    void editImage();
    void editSettings();
    QMetaObject::Connection clipboardTracking;
    bool processing = false;
    QStringList selectedPaths() const;
    EdgePanel *edge = nullptr;
    bool references = true, autoShots = false, expiryPaused = false;
    QPushButton *pendingButton = nullptr;
    QString chatFolder;
    QList<Inbox::Pending> waiting;
    QTimer waitTimer;
    QElapsedTimer uptime;
    QDialog *waitDialog = nullptr;
    QListWidget *pendingList = nullptr;
    bool checkingPending = false;
    int routeIndex = 0;
    void select(const QStringList &ids);
    void archiveSelected(bool archive);
    void changeMark(Shelf::Mark type, bool on);
    void markShared(const QStringList &selected);
    void browse(const QStringList &files, bool chat);
    void intake(QStringList files, bool fromDrop, bool forceWechat = false);
    void waitFor(QStringList paths);
    void checkWaiting();
    void updateWaiting();
    void ensureEdge();
    void ensureStation();
    void setFolder(const QString &dir);
    void setupAutoShots();
    struct Result {
        QStringList selected, errors;
        QString message, followUp = {};
        QImage pixels = {};
        quint32 clipboardSequence = 0;
    };
    Shelf &store;
    QList<Item> rows;
    FileList *list = nullptr;
    QFrame *dropArea;
    QSystemTrayIcon *tray = nullptr;
    QPushButton *pdf, *jpg, *png, *office, *copy, *copyImage, *save, *remove, *pin, *up, *down, *all, *sort,
        *edit, *engine;
    QLabel *title, *usage, *status, *count, *suggestion, *miniCount, *dropTitle, *dropText, *art;
    QProgressBar *progress;
    QWidget *full, *mini, *empty, *toolsLine, *footerLine, *transferLine;
    bool busy = false, dragging = false, compact = false, shortWindow = false;
    QSize normalSize;
    QPoint normalPosition;
    QFutureWatcher<Result> worker;
    QFutureWatcher<QImage> thumbnails;
    QTimer thumbTimer;
    QSet<QString> thumbTried;
    QHash<QString, QImage> thumbImages;
    QList<QPersistentModelIndex> thumbRows;
    QString thumbId;
    void releaseThumbnails();
    void loadThumbnail();
    void start(QString message, std::function<Result()> task);
    void feedback(const QString &text, const QString &tone = "hint");
    void reportProgress(int index, int total, qint64 done, qint64 size);
    void actions();
    void sendOut(bool drag, QListWidget *source = nullptr);
    void copyPixels();
    void exportTo();
    void trash();
    void preview();
    QStringList visibleIds() const;
    void moveBy(int delta);
    void setMini(bool enabled);
    void fitScreen();
    void highlight(bool on);
    void warn(const QString &text);
    bool closeAllowed();
    void pick(const QString &operation = {});
    QString chooseEngine(const QStringList &paths);
    void chooseLibreOffice();
    void namePdf();
#ifdef Q_OS_WIN
    Streams::Reader streamReader;
    ChatAssist::Capture chatCapture;
    QPointer<QProcess> downloadHelper;
    void tryDownload(const ChatAssist::Ticket &ticket, const QString &path);
    HWND registeredWindow = nullptr;
    QMetaObject::Connection screenTracking;
    QKeySequence globalSequence;
    void registerNative();
    bool registerShortcut(const QKeySequence &sequence);
    void shortcutDialog();
#endif
};
