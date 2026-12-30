#include "browser.h"
#include "choice.h"
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
LocalBrowser::LocalBrowser(QString settings, bool wechat, QWidget *parent)
    : QWidget(parent), settingsFile(std::move(settings)), chat(wechat) {
    setObjectName(chat ? "wechatBrowser" : "localBrowser");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    auto *pathLine = new QHBoxLayout;
    parentDir = actionButton("", "up", "flat");
    parentDir->setToolTip("上级文件夹");
    parentDir->setVisible(!chat);
    pathLine->addWidget(parentDir);
    where = labelOf(chat ? "尚未连接微信文件夹" : "尚未选择文件夹", "captionStrong");
    where->setMinimumWidth(0);
    where->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pathLine->addWidget(where, 1);
    auto *chooseDir = actionButton("选目录", "folder", "flat");
    auto *reload = actionButton("刷新", {}, "link");
    auto *forget = actionButton("断开", {}, "flat");
    forget->setToolTip("忘记目录并清空浏览列表，保留所有磁盘文件");
    for (auto *b : {chooseDir, reload, forget})
        pathLine->addWidget(b);
    layout->addLayout(pathLine);
    auto *searchLine = new QHBoxLayout;
    filter = new QLineEdit;
    filter->setClearButtonEnabled(true);
    filter->setPlaceholderText(chat ? "搜索已下载的文件" : "搜索当前文件夹");
    filter->setMinimumWidth(70);
    kind = new ChoiceBox;
    kind->addItems({"全部", "图片", "文档", "PDF", "视频", "音频", "压缩包", "其他"});
    kind->setFixedWidth(85);
    age = new ChoiceBox;
    age->addItems({"不限时间", "今天", "近 7 天", "近 30 天"});
    age->setFixedWidth(98);
    searchLine->addWidget(filter, 1);
    searchLine->addWidget(kind);
    searchLine->addWidget(age);
    layout->addLayout(searchLine);
    list = new QListWidget;
    list->setObjectName("localResults");
    list->setUniformItemSizes(true);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setTextElideMode(Qt::ElideMiddle);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setStyleSheet("QListWidget::item{padding:6px 3px;border-radius:6px;color:#243B59;}"
                        "QListWidget::item:selected{background:#E7F0FF;color:#174CBC;}"
                        "QListWidget::item:hover:!selected{background:#F4F7FC;}");
    layout->addWidget(list, 1);
    status = labelOf("", "hint");
    status->setWordWrap(true);
    status->setMinimumHeight(34);
    layout->addWidget(status);
    auto *bar = new QHBoxLayout;
    auto *locate = actionButton("打开目录", {}, "flat");
    locate->setToolTip("在资源管理器中打开所选文件所在目录");
    import = actionButton("加入暂存", "drop", "primary");
    bar->addWidget(locate);
    bar->addStretch();
    bar->addWidget(import);
    layout->addLayout(bar);
    connect(chooseDir, &QPushButton::clicked, this, [this] { choose(); });
    connect(reload, &QPushButton::clicked, this, [this] { refresh(); });
    connect(forget, &QPushButton::clicked, this, [this] { connectFolder({}); });
    connect(parentDir, &QPushButton::clicked, this, [this] {
        if (current.isEmpty())
            return;
        QDir dir(current);
        if (dir.cdUp())
            setPath(dir.path());
    });
    connect(filter, &QLineEdit::textChanged, this, [this] { redraw(); });
    for (auto *combo : {kind, age})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { redraw(); });
    connect(list, &QListWidget::itemSelectionChanged, this, [this] {
        bool files = !list->selectedItems().isEmpty();
        for (auto *item : list->selectedItems())
            files &= !item->data(Qt::UserRole + 1).toBool();
        import->setEnabled(files);
    });
    connect(list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (item->data(Qt::UserRole + 1).toBool())
            setPath(item->data(Qt::UserRole).toString());
        else
            bring();
    });
    connect(import, &QPushButton::clicked, this, [this] { bring(); });
    connect(locate, &QPushButton::clicked, this, [this] {
        QString dir = current;
        if (auto *row = list->currentItem()) {
            dir = row->data(Qt::UserRole).toString();
            if (!row->data(Qt::UserRole + 1).toBool())
                dir = QFileInfo(dir).absolutePath();
        }
        if (Inbox::canBrowse(dir))
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        else
            status->setText("请先选择一个本机文件夹。");
    });
    const QSettings prefs(settingsFile, QSettings::IniFormat);
    folder = prefs.value(chat ? "wechat/directory" : "browse/directory").toString();
    current = folder;
    redraw();
}
LocalBrowser::~LocalBrowser() {
    cancel();
}
void LocalBrowser::cancel() {
    if (stop)
        stop->store(true);
    stop.reset();
}
void LocalBrowser::open(const QString &text) {
    QSettings prefs(settingsFile, QSettings::IniFormat);
    const auto dir = prefs.value(chat ? "wechat/directory" : "browse/directory").toString();
    if (dir != folder)
        current = folder = dir;
    if (!text.isEmpty()) {
        filter->setText(text);
        kind->setCurrentIndex(0);
        age->setCurrentIndex(0);
    }
    refresh();
}
void LocalBrowser::choose() {
    const auto path = QFileDialog::getExistingDirectory(
        this, chat ? "选择微信已下载文件所在的 File 或下载目录" : "选择要浏览的文件夹", current,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!path.isEmpty())
        connectFolder(QDir::cleanPath(path));
}
void LocalBrowser::connectFolder(const QString &path) {
    if (!path.isEmpty() && !Inbox::canBrowse(path, chat)) {
        status->setText(chat ? "请选择微信的 File 或下载子目录，不支持账号目录或链接。"
                             : "请选择本机普通文件夹。");
        return;
    }
    QSettings prefs(settingsFile, QSettings::IniFormat);
    prefs.setValue(chat ? "wechat/directory" : "browse/directory", path);
    prefs.sync();
    if (prefs.status() != QSettings::NoError) {
        status->setText("无法保存目录设置。");
        return;
    }
    folder = path;
    if (directoryChanged)
        directoryChanged(folder);
    setPath(path);
}
void LocalBrowser::setPath(const QString &path) {
    current = path;
    filter->clear();
    refresh();
}
void LocalBrowser::refresh() {
    cancel();
    page = {};
    redraw();
    parentDir->setEnabled(!current.isEmpty() && !QDir(current).isRoot());
    const auto shown = QDir::toNativeSeparators(current);
    where->setText(shown.isEmpty()
                       ? (chat ? "未连接微信" : "未选目录")
                       : where->fontMetrics().elidedText(shown, Qt::ElideLeft, qMax(124, where->width())));
    where->setToolTip(Qt::convertFromPlainText(shown));
    if (current.isEmpty())
        return;
    status->setText("正在读取本机目录…");
    auto *watcher = new QFutureWatcher<Inbox::Page>(this);
    stop = std::make_shared<std::atomic<bool>>(false);
    connect(watcher, &QFutureWatcher<Inbox::Page>::finished, this, [this, watcher, flag = stop] {
        watcher->deleteLater();
        if (flag != stop || flag->load())
            return;
        page = watcher->future().takeResult();
        redraw();
    });
    watcher->setFuture(QtConcurrent::run(
        [dir = current, flag = stop, isChat = chat] { return Inbox::scan(dir, isChat, flag); }));
}
void LocalBrowser::redraw() {
    const QSignalBlocker hold(list);
    list->clear();
    import->setEnabled(false);
    if (current.isEmpty()) {
        status->setText(
            chat ? "在微信设置中查看文件保存位置，选择已下载文件的目录。仅在本机列出文件，不读取聊天记录。"
                 : "选择本机目录后，双击进入子文件夹或把文件加入暂存。");
        return;
    }
    if (!page.error.isEmpty()) {
        status->setText(page.error);
        return;
    }
    const auto needle = filter->text().trimmed();
    const auto threshold = QDate::currentDate()
                               .addDays(age->currentIndex() == 2   ? -6
                                        : age->currentIndex() == 3 ? -29
                                                                   : 0)
                               .startOfDay()
                               .toMSecsSinceEpoch();
    int count = 0;
    for (const auto &e : page.entries) {
        auto name = QFileInfo(e.path).fileName();
        if (!name.contains(needle, Qt::CaseInsensitive) ||
            (!e.folder && ((age->currentIndex() && e.modified < threshold) ||
                           (kind->currentIndex() && Inbox::category(e.path) != kind->currentText()))))
            continue;
        if (++count > 400)
            continue;
        const QString meta = e.folder ? "文件夹"
                                      : QDateTime::fromMSecsSinceEpoch(e.modified).toString("MM-dd HH:mm") +
                                            "   " + prettySize(e.size);
        auto *item = new QListWidgetItem(glyph(e.folder ? "folder" : "doc", e.folder ? "#D99027" : "#3865CD"),
                                         name + "    " + meta, list);
        item->setData(Qt::UserRole, e.path);
        item->setData(Qt::UserRole + 1, e.folder);
        item->setToolTip(Qt::convertFromPlainText(QDir::toNativeSeparators(e.path) + "\n" + meta));
    }
    auto text = count ? QString("共 %1 项").arg(count) : QString("没有匹配的文件");
    if (count > 400 || page.limited)
        text += "  ·  已限制列表，请缩小范围";
    else
        text += chat ? "  ·  仅显示本地文件，同名时请核对目录和时间" : "  ·  双击进入目录或暂存文件";
    status->setText(text);
}
void LocalBrowser::bring() {
    QStringList files;
    for (int i = 0; i < list->count(); ++i) {
        auto *item = list->item(i);
        if (item->isSelected() && !item->data(Qt::UserRole + 1).toBool())
            files << item->data(Qt::UserRole).toString();
    }
    if (!files.isEmpty() && receiveFiles)
        receiveFiles(files, chat);
}
