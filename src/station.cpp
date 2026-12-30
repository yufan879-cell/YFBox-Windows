#include "window.h"
#include "edge.h"
#include "studio.h"
#include "transfer.h"
#include "browser.h"
#include <QtConcurrent/QtConcurrentRun>

QString Window::preferences() const {
    return QDir(store.root()).filePath("preferences.ini");
}
void Window::ensureEdge() {
    if (!edge)
        edge = new EdgePanel(*this);
}
void Window::launch(bool main, bool bar) {
    ensureEdge();
#ifdef Q_OS_WIN
    registerNative();
#endif
    if (tray) {
        qApp->setQuitOnLastWindowClosed(false);
        edge->launch(false);
    }
    if (main || bar || !tray || !edge->isEnabledByUser()) {
        ensureStation();
        show();
        if (bar)
            showMini();
    }
}
void Window::showEdge(bool expand) {
    ensureEdge();
    edge->launch(expand);
    if (!waiting.isEmpty())
        updateWaiting();
}
void Window::openPage(int index) {
    reveal();
    if (studio)
        studio->open(index);
}
void Window::select(const QStringList &selection) {
    if (busy || dragging)
        return;
    const QSet<QString> ids(selection.cbegin(), selection.cend());
    const QSignalBlocker block(list);
    list->clearSelection();
    QListWidgetItem *first = nullptr;
    bool anyHidden = false;
    for (int i = 0; i < list->count(); ++i) {
        auto *item = list->item(i);
        if (ids.contains(item->data(Qt::UserRole).toString())) {
            item->setSelected(true);
            anyHidden |= item->isHidden();
            if (!first)
                first = item;
        }
    }
    if (first)
        list->setCurrentItem(first, QItemSelectionModel::NoUpdate);
    if (studio && studio->onStation() && isVisible() && anyHidden)
        studio->filterForSelected();
    actions();
}
void Window::archiveSelected(bool archive) {
    changeMark(Shelf::History, archive);
}
void Window::changeMark(Shelf::Mark which, bool on) {
    if (busy || dragging || ids().isEmpty())
        return;
    try {
        const auto selected = ids();
        store.mark(selected, which, on);
        refresh(which == Shelf::History ? QStringList() : selected);
        if (which == Shelf::History)
            feedback(on ? "已移至历史，磁盘文件保持原样。" : "已移回暂存。", "success");
        else
            feedback("已更新文件标记。", "success");
    } catch (const std::exception &e) {
        warn(QString::fromUtf8(e.what()));
    }
}
void Window::markShared(const QStringList &selected) {
    try {
        store.mark(selected, Shelf::Shared, true);
        rows = store.items();
        if (studio && studio->onStation())
            studio->updateSelection();
        if (studio && routeIndex == 3)
            QTimer::singleShot(0, this, [this] {
                if (!busy && routeIndex == 3)
                    studio->listCopies();
            });
    } catch (const std::exception &) {
        feedback("请先完成粘贴。无法更新已分享标记，已暂停本次自动清理。", "attention");
        expiryPaused = true;
    }
}
void Window::browse(const QStringList &files, bool chat) {
    if (!dragging && !busy)
        intake(files, false, chat);
}
void Window::setFolder(const QString &folder) {
    chatFolder = folder;
}
void Window::intake(QStringList paths, bool drop, bool forceWechat) {
    if (busy || dragging || paths.isEmpty())
        return;
    paths.removeDuplicates();
    QStringList ready, later;
    for (const auto &path : paths) {
        const bool chat = forceWechat || Inbox::wechat(path, chatFolder);
        // Hold a completed attachment before returning from OLE. For a writer,
        // incomplete file or a missing name only, wait for two stable observations.
        if (chat || Inbox::partial(path)) {
            const auto state = Inbox::check(path, true);
            const bool changing =
                state.complete && QFileInfo(path).lastModified().msecsTo(QDateTime::currentDateTime()) < 1200;
            if (!state.complete || (changing && !drop)) {
                later << path;
                continue;
            }
        }
        ready << path;
    }
    if (!later.isEmpty())
        waitFor(later);
    if (!ready.isEmpty())
        addFiles(ready, {}, drop, forceWechat ? "wechat" : QString());
}
void Window::waitFor(QStringList paths) {
    const auto now = uptime.elapsed();
    for (const auto &file : paths) {
        if (waiting.size() >= 64) {
            feedback("等待列表已达 64 项，请分批处理。", "attention");
            break;
        }
        if (std::any_of(waiting.cbegin(), waiting.cend(),
                        [&](const auto &e) { return !e.path.compare(file, Qt::CaseInsensitive); }))
            continue;
        waiting.append({file, {}, "等待微信交付本地文件", now});
    }
    updateWaiting();
}
void Window::updateWaiting() {
#ifdef Q_OS_WIN
    if (downloadHelper && waiting.size() != 1)
        downloadHelper->kill();
#endif
    if (pendingList) {
        auto current = qMax(0, pendingList->currentRow());
        pendingList->clear();
        for (const auto &entry : waiting) {
            auto *row = new QListWidgetItem(QFileInfo(entry.path).fileName() + "\n" + entry.issue, pendingList);
            row->setToolTip(Qt::convertFromPlainText(QDir::toNativeSeparators(entry.path)));
        }
        if (!waiting.isEmpty())
            pendingList->setCurrentRow(qMin(current, int(waiting.size()) - 1));
    }
    const int active =
        int(std::count_if(waiting.begin(), waiting.end(), [](const auto &e) { return !e.expired; }));
    const QString text = waiting.isEmpty() ? QString()
                         : active          ? QString("正在等待 %1 个附件  ·  查看进度").arg(active)
                                           : QString("%1 个附件待确认  ·  重试或选取原件").arg(waiting.size());
    if (edge)
        edge->setPending(int(waiting.size()), text);
    if (pendingButton) {
        pendingButton->setVisible(!waiting.isEmpty());
        pendingButton->setText(text);
    }
    if (!waiting.isEmpty() && !busy)
        feedback(text, "attention");
    if (active && !waitTimer.isActive())
        waitTimer.start();
    if (!active)
        waitTimer.stop();
    if (waiting.isEmpty() && waitDialog)
        waitDialog->accept();
}
void Window::checkWaiting() {
    if (waiting.isEmpty() || checkingPending || busy || dragging)
        return;
    checkingPending = true;
    auto *watcher = new QFutureWatcher<QList<Inbox::Check>>(this);
    const auto before = waiting;
    connect(watcher, &QFutureWatcher<QList<Inbox::Check>>::finished, this, [this, watcher, before] {
        const auto observations = watcher->future().takeResult();
        watcher->deleteLater();
        checkingPending = false;
        if (busy || dragging)
            return;
        QStringList ready;
        for (int i = 0; i < before.size(); ++i) {
            const auto &old = before[i];
            auto it = std::find_if(waiting.begin(), waiting.end(),
                                   [&](const auto &e) { return e.path == old.path && e.start == old.start; });
            if (it != waiting.end() && it->observe(observations[i], uptime.elapsed())) {
                ready << it->path;
                waiting.erase(it);
            }
        }
        updateWaiting();
        if (!ready.isEmpty())
            addFiles(ready, {}, true, "wechat");
    });
    watcher->setFuture(QtConcurrent::run([before] {
        QList<Inbox::Check> observations;
        for (const auto &entry : before)
            observations << (entry.expired ? Inbox::Check() : Inbox::check(entry.path, true));
        return observations;
    }));
}
void Window::showWaiting() {
    if (waitDialog) {
        waitDialog->raise();
        return;
    }
    if (waiting.isEmpty()) {
        feedback("没有正在等待的附件。");
        return;
    }
    QDialog dlg(edge && edge->isVisible() && edge->isExpanded() ? static_cast<QWidget *>(edge) : this);
    dlg.setWindowTitle("待接收的附件");
    dlg.resize(510, 370);
    waitDialog = &dlg;
    auto *box = new QVBoxLayout(&dlg);
    box->setContentsMargins(18, 18, 18, 18);
    box->setSpacing(12);
    box->addWidget(labelOf("等待本地文件", "title"));
    auto *help = labelOf("请在微信中点下载。文件写完后会自动接收，最多等 60 "
                         "秒。\n文件名或位置变化时请手动选择，跳过只移除等待记录。");
    help->setWordWrap(true);
    box->addWidget(help);
    pendingList = new QListWidget;
    pendingList->setStyleSheet("QListWidget::item{padding:7px;border-radius:6px;color:#284368;}"
                               "QListWidget::item:selected{background:#EDF4FF;color:#2050A8;}");
    box->addWidget(pendingList, 1);
    auto *bar = new QHBoxLayout;
    auto *again = actionButton("重试"), *skip = actionButton("跳过", {}, "flat"),
         *choose = actionButton("选取原件", "folder"), *lookup = actionButton("在微信目录查找", {}, "accent"),
         *back = actionButton("返回", {}, "link");
    for (auto *b : {again, skip, choose, lookup, back})
        bar->addWidget(b);
    box->addLayout(bar);
    connect(back, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(again, &QPushButton::clicked, &dlg, [&] {
        const auto i = pendingList->currentRow();
        if (i < 0 || i >= waiting.size())
            return;
        waiting[i] = Inbox::Pending{waiting[i].path, {}, "正在重新检查", uptime.elapsed()};
        updateWaiting();
    });
    connect(skip, &QPushButton::clicked, &dlg, [&] {
        const auto i = pendingList->currentRow();
        if (i < 0 || i >= waiting.size())
            return;
        waiting.removeAt(i);
        updateWaiting();
    });
    QString query;
    connect(lookup, &QPushButton::clicked, &dlg, [&] {
        const auto i = pendingList->currentRow();
        if (i < 0 || i >= waiting.size())
            return;
        query = QFileInfo(waiting[i].path).completeBaseName();
        dlg.accept();
    });
    connect(choose, &QPushButton::clicked, &dlg, [&] {
        const auto i = pendingList->currentRow();
        if (i < 0 || i >= waiting.size() || busy)
            return;
        const auto requested = waiting[i].path;
        const auto path = QFileDialog::getOpenFileName(&dlg, "选择对应的本地原件", chatFolder);
        if (path.isEmpty() || busy)
            return;
        if (!Inbox::check(path, true).complete) {
            help->setText("此文件仍不可用，请检查是否下载完整。");
            return;
        }
        const auto removed = waiting.removeIf([&](const auto &entry) { return entry.path == requested; });
        if (!removed)
            return;
        updateWaiting();
        addFiles({path}, {}, true, "wechat");
        dlg.accept();
    });
    updateWaiting();
    dlg.exec();
    waitDialog = nullptr;
    pendingList = nullptr;
    if (!query.isEmpty()) {
        showEdge(true);
        edge->showChat(query);
    }
}
#ifdef Q_OS_WIN
void Window::tryDownload(const ChatAssist::Ticket &ticket, const QString &path) {
    if (!chatCapture.active() || !ticket.pid || downloadHelper || !ChatAssist::eligible(path))
        return;
    const auto exe = QDir(QCoreApplication::applicationDirPath()).filePath("YFBoxAssist.exe");
    if (!QFileInfo(exe).isFile() || QFileInfo(exe).isSymLink())
        return;
    // Queue the request after OLE releases the drag. One ticket, one process,
    // one attempt. A missing accessibility provider is an ordinary manual fallback.
    QTimer::singleShot(90, this, [this, ticket, path, exe] {
        if (!chatCapture.active() || !ticket.current(GetTickCount64()) || !ticket.foreground() ||
            downloadHelper || waiting.size() != 1 || waiting.first().path != path || waiting.first().expired ||
            !ChatAssist::eligible(path))
            return;
        auto *process = new QProcess(this);
        downloadHelper = process;
        process->setCreateProcessArgumentsModifier(
            [](QProcess::CreateProcessArguments *args) { args->flags |= CREATE_NO_WINDOW; });
        process->setWorkingDirectory(QCoreApplication::applicationDirPath());
        process->setStandardErrorFile(QProcess::nullDevice());
        process->setStandardOutputFile(QProcess::nullDevice());
        auto finish = [this, path, process](bool success) {
            if (downloadHelper != process)
                return;
            downloadHelper = nullptr;
            process->deleteLater();
            if (!busy && waiting.size() == 1 && waiting.first().path == path)
                feedback(success ? "已请求下载，正在等待本地文件。"
                                 : "无法唯一确认下载按钮，请在微信中手动下载。",
                         "attention");
        };
        connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus how) {
            finish(how == QProcess::NormalExit && code == 0);
        });
        connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish(false);
        });
        connect(process, &QProcess::started, this, [process, ticket, path] {
            process->write(ChatAssist::request(ticket, path));
            process->closeWriteChannel();
        });
        QTimer::singleShot(3500, process, [process] {
            if (process->state() != QProcess::NotRunning)
                process->kill();
        });
        process->start(exe, QStringList{});
    });
}
#endif
void Window::setupAutoShots() {
    disconnect(clipboardTracking);
    if (!autoShots)
        return;
    auto *clip = QApplication::clipboard();
    clipboardTracking = connect(clip, &QClipboard::dataChanged, this, [this, clip] {
        if (!autoShots || busy || dragging || clip->ownsClipboard() || QApplication::activeModalWidget())
            return;
        QTimer::singleShot(80, this, [this, clip] {
            if (!autoShots || busy || dragging || clip->ownsClipboard() || QApplication::activeModalWidget())
                return;
            const auto *data = clip->mimeData();
            if (data && Transfer::classify(data) == Transfer::Content::Image && !data->hasText() &&
                !data->hasHtml())
                receive(data);
        });
    });
}
