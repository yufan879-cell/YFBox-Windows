#include "studio.h"
#include "window.h"
#include "edge.h"
#include "browser.h"
#include "convert.h"
#include "support.h"
#include "choice.h"

namespace {
const QStringList navIcons{"station", "switch", "flow", "history", "clean", "parts"};
QString sectionTitle(int i) {
    return QStringList{"文件站", "转换", "工作流", "临时副本", "清缓存", "组件"}[i];
}
} // namespace

QWidget *Studio::card(const QString &style) {
    auto *frame = new QFrame;
    frame->setObjectName(style.isEmpty() ? "card" : style);
    return frame;
}
QVBoxLayout *Studio::column(QWidget *parent) {
    auto *v = new QVBoxLayout(parent);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(9);
    return v;
}
QPushButton *Studio::button(QBoxLayout *layout, QString title, QString icon, QString style,
                            std::function<void()> action) {
    auto *b = actionButton(title, icon, style);
    if (layout)
        layout->addWidget(b);
    connect(b, &QPushButton::clicked, this, std::move(action));
    return b;
}
void Studio::info(QVBoxLayout *layout, QString title, QString subtitle, QString iconName, QString label,
                  std::function<void()> action) {
    auto *panel = card("whiteCard");
    auto *h = new QHBoxLayout(panel);
    h->setContentsMargins(16, 13, 16, 13);
    h->setSpacing(12);
    auto *icon = new QLabel;
    icon->setPixmap(glyph(iconName, "#315FC5").pixmap(23, 23));
    h->addWidget(icon);
    auto *v = new QVBoxLayout;
    v->setSpacing(4);
    v->addWidget(labelOf(title, "captionStrong"));
    auto *message = labelOf(subtitle, "hint");
    message->setWordWrap(true);
    message->setMinimumWidth(145);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(message);
    h->addLayout(v, 1);
    if (!label.isEmpty())
        button(h, label, {}, "light", action);
    layout->addWidget(panel);
}
Studio::Studio(Window &w, QWidget *station) : QWidget(&w), host(w) {
    setObjectName("studio");
    auto *body = new QHBoxLayout(this);
    body->setSpacing(0);
    body->setContentsMargins(0, 0, 0, 0);
    rail = new QFrame;
    rail->setObjectName("rail");
    auto *sidebar = new QVBoxLayout(rail);
    sidebar->setContentsMargins(12, 20, 12, 15);
    sidebar->setSpacing(5);
    auto *brand = new QHBoxLayout;
    brand->setContentsMargins(0, 0, 0, 0);
    brand->setSpacing(7);
    auto *mark = new QLabel;
    mark->setAlignment(Qt::AlignCenter);
    mark->setPixmap(glyph("logo").pixmap(44, 44));
    brand->addWidget(mark);
    brandText = new QWidget;
    auto *labels = new QVBoxLayout(brandText);
    labels->setContentsMargins(0, 0, 0, 0);
    labels->setSpacing(0);
    labels->addWidget(labelOf("YF box", "brand"));
    labels->addWidget(labelOf("Windows", "eyebrow"));
    brand->addWidget(brandText, 1);
    sidebar->addLayout(brand);
    sidebar->addSpacing(18);
    auto *group = new QButtonGroup(this);
    for (int i = 0; i < 6; ++i) {
        auto *b = button(sidebar, {}, navIcons[i], "nav", [this, i] { open(i); });
        b->setIconSize(QSize(19, 19));
        b->setCheckable(true);
        group->addButton(b, i);
        b->setAccessibleName(sectionTitle(i));
        b->setToolTip(sectionTitle(i) + QString("    Ctrl+%1").arg(i + 1));
        nav << b;
        if (i == 2) {
            auto *line = new QFrame;
            line->setObjectName("rule");
            line->setFixedHeight(1);
            sidebar->addSpacing(4);
            sidebar->addWidget(line);
            sidebar->addSpacing(4);
        }
    }
    sidebar->addStretch();
    prefs = button(sidebar, "设置", "settings", "nav", [this] { settings(); });
    prefs->setIconSize({19, 19});
    prefs->setToolTip("设置");
    support = button(sidebar, "打赏", "heart", "nav", [this] { Support::show(&host); });
    support->setIconSize({19, 19});
    support->setProperty("donate", true);
    support->setToolTip("打赏支持作者，所有功能永久免费");
    stamp = labelOf("YF Lab    ·    0.5.1 Beta", "eyebrow");
    stamp->setAlignment(Qt::AlignCenter);
    sidebar->addSpacing(6);
    sidebar->addWidget(stamp);
    body->addWidget(rail);
    auto *right = new QVBoxLayout;
    right->setSpacing(0);
    stack = new QStackedWidget;
    stack->setObjectName("body");
    stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    stack->addWidget(station);
    for (int i = 1; i < 6; ++i) {
        auto *page = new QScrollArea;
        page->setWidgetResizable(true);
        page->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        page->setFrameShape(QFrame::NoFrame);
        page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        stack->addWidget(page);
    }
    right->addWidget(stack, 1);
    bar = new QWidget;
    auto *line = new QHBoxLayout(bar);
    line->setContentsMargins(25, 5, 24, 15);
    barLabel = labelOf("", "hint");
    barLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    meter = new QProgressBar;
    meter->setTextVisible(false);
    meter->setFixedWidth(110);
    line->addWidget(barLabel, 1);
    line->addWidget(meter);
    stop = button(line, "取消任务", {}, "danger", [this] {
        if (host.cancelTask) {
            host.cancelTask->store(true);
            stop->setEnabled(false);
            barLabel->setText("正在结束当前步骤…");
        }
    });
    right->addWidget(bar);
    bar->hide();
    body->addLayout(right, 1);
    host.filterLine = new QWidget;
    auto *line2 = new QHBoxLayout(host.filterLine);
    line2->setContentsMargins(0, 0, 0, 0);
    line2->setSpacing(6);
    filter = new ChoiceBox;
    filter->setObjectName("stationFilter");
    filter->addItems({"暂存", "历史", "收藏", "固定", "转换结果", "全部"});
    filter->setFixedWidth(112);
    line2->addWidget(filter);
    search = new QLineEdit;
    search->setObjectName("stationSearch");
    search->setPlaceholderText("搜索文件名");
    search->setClearButtonEnabled(true);
    search->setMinimumWidth(95);
    line2->addWidget(search, 1);
    editor = button(line2, "标注", "edit", "flat", [this] { host.editImage(); });
    editor->setToolTip("裁剪、遮挡敏感内容或添加文字");
    button(line2, "转换", "switch", "accent", [this] { open(1); });
    more = button(line2, "更多", "more", "flat",
                  [this] { stationMenu(more->mapToGlobal(QPoint(0, more->height()))); });
    auto *box = static_cast<QVBoxLayout *>(station->layout());
    box->insertWidget(box->indexOf(host.toolsLine), host.filterLine);
    connect(search, &QLineEdit::textChanged, this, [this] { filterRows(); });
    connect(filter, &QComboBox::currentIndexChanged, this, [this] { filterRows(); });
    host.list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(host.list, &QListWidget::customContextMenuRequested, this, [this](QPoint at) {
        auto *row = host.list->itemAt(at);
        if (row && !row->isSelected())
            host.select({row->data(Qt::UserRole).toString()});
        stationMenu(host.list->viewport()->mapToGlobal(at));
    });
    nav[0]->setChecked(true);
    adjust();
    // A restored shelf already has rows, but the view is still empty here.
    // Window::refresh applies the first filter after creating every list item.
}
bool Studio::onStation() const {
    return index == 0;
}
void Studio::adjust() {
    compact = host.width() < 825;
    rail->setFixedWidth(compact ? 72 : 169);
    auto *side = static_cast<QVBoxLayout *>(rail->layout());
    side->setContentsMargins(compact ? 11 : 13, host.height() < 550 ? 10 : 21, compact ? 11 : 13, 12);
    side->setSpacing(host.height() < 550 ? 2 : 5);
    brandText->setVisible(!compact);
    stamp->setVisible(!compact && host.height() >= 520);
    for (int i = 0; i < nav.size() + 2; ++i) {
        auto *b = i < nav.size() ? nav[i] : i == 6 ? prefs : support;
        const auto caption = i < nav.size() ? sectionTitle(i) : i == 6 ? QString("设置") : QString("打赏");
        b->setProperty("narrow", compact);
        b->setText(compact ? "" : caption);
        b->setAccessibleName(caption);
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
}
void Studio::open(int page) {
    if (host.busy || host.dragging || page < 0 || page >= 6)
        return;
    if (page && !qobject_cast<QScrollArea *>(stack->widget(page))->widget())
        buildPage(page);
    index = page;
    host.routeIndex = index;
    stack->setCurrentIndex(index);
    for (int i = 0; i < nav.size(); ++i)
        nav[i]->setIcon(glyph(navIcons[i], i == index ? "#1F56D1" : "#526882"));
    nav[index]->setChecked(true);
    bar->hide();
    if (index == 0) {
        filterForSelected();
        host.thumbTimer.start();
    } else
        host.releaseThumbnails();
    if (index == 3)
        listCopies();
    if (index == 5)
        refreshEngines();
    updateSelection();
}
void Studio::buildPage(int page) {
    auto *scroll = static_cast<QScrollArea *>(stack->widget(page));
    auto *paper = new QWidget;
    paper->setObjectName("sheet");
    auto *v = new QVBoxLayout(paper);
    v->setContentsMargins(24, 20, 24, 19);
    v->setSpacing(13);
    const QStringList descriptions{{},
                                   "选择输入顺序和输出格式，结果会自动加入文件站。",
                                   "把常用步骤存成预设。运行前可核对输入和处理顺序。",
                                   "只管理站内副本和转换结果。原件引用不在这里。",
                                   "扫描 C 盘已知的缓存目录，确认后再清理。",
                                   "查看此设备可用的本地处理工具。"};
    auto *head = new QHBoxLayout;
    head->addWidget(labelOf(sectionTitle(page), "pageTitle"));
    head->addStretch();
    if (page <= 2) {
        button(head, "从文件站选取", "station", "flat", [this] { open(0); });
        button(head, "添加文件", "plus", "accent", [this] { host.pick(); });
    } else if (page == 5)
        button(head, "校验扩展组件", "done", "accent", [this] { verifyComponents(); });
    v->addLayout(head);
    v->addWidget(labelOf(descriptions[page], "caption"));
    if (page == 1)
        conversion(v);
    else if (page == 2)
        workflows(v);
    else if (page == 3)
        temporary(v);
    else if (page == 4)
        cache(v);
    else if (page == 5)
        components(v);
    scroll->setWidget(paper);
}
void Studio::updateSelection() {
    if (updating || host.busy)
        return;
    QScopedValueRollback<bool> hold(updating, true);
    const auto selected = host.selectedPaths();
    editor->setVisible(selected.size() == 1 && Convert::isImage(selected.first()));
    if (index == 1 && tx.group) {
        refreshFiles();
        listActions();
    } else if (index == 2 && flows.list)
        showFlow();
}
void Studio::reflect(const QString &msg, const QString &tone) {
    barLabel->setObjectName(tone);
    barLabel->setToolTip(Qt::convertFromPlainText(msg));
    barLabel->setText(
        barLabel->fontMetrics().elidedText(msg, Qt::ElideRight, qMax(320, barLabel->width() - 3)));
    barLabel->style()->unpolish(barLabel);
    barLabel->style()->polish(barLabel);
    bar->setVisible(index != 0 || host.processing);
    meter->setVisible(host.busy);
    stop->setVisible(host.cancelTask && host.busy);
}
void Studio::taskState() {
    rail->setEnabled(!host.busy);
    stack->setEnabled(!host.busy);
    meter->setVisible(host.busy);
    if (host.busy)
        meter->setRange(0, 0);
    stop->setEnabled(true);
    stop->setVisible(host.cancelTask && host.busy);
    if (!host.busy && !index)
        bar->hide();
    if (!host.busy && index == 5)
        refreshEngines();
}
void Studio::progress(int percent) {
    meter->setRange(0, 100);
    meter->setValue(percent);
}

void Studio::filterRows(bool clear) {
    if (!filter || updating || host.busy || host.list->count() != host.rows.size())
        return;
    QSignalBlocker lock(host.list);
    if (clear) {
        const QSignalBlocker l1(search), l2(filter);
        search->clear();
        filter->setCurrentIndex(0);
    }
    int shown = 0;
    qint64 bytes = 0;
    const auto query = search->text().trimmed();
    int choice = filter->currentIndex();
    for (int i = 0; i < host.rows.size(); ++i) {
        const auto &file = host.rows[i];
        auto *item = host.list->item(i);
        const bool matches = choice == 0   ? !file.history
                             : choice == 1 ? file.history
                             : choice == 2 ? file.starred
                             : choice == 3 ? file.pinned
                             : choice == 4 ? file.kind == "result"
                                           : true;
        const bool visible = matches && item->text().contains(query, Qt::CaseInsensitive);
        item->setHidden(!visible);
        if (!visible)
            item->setSelected(false);
        else {
            ++shown;
            bytes += file.bytes;
        }
    }
    host.title->setText(QString("%1  %2").arg(filter->currentText()).arg(shown));
    host.usage->setText("  " + prettySize(bytes));
    host.filterLine->setVisible(!host.rows.isEmpty());
    host.actions();
    if (!host.rows.isEmpty() && !shown)
        host.feedback("没有匹配的项目。可以更换筛选条件或清空搜索。");
    host.thumbTimer.start();
}
void Studio::filterForSelected() {
    const auto selected = host.ids();
    if (!selected.isEmpty()) {
        bool history = false, live = false, hidden = false;
        for (int i = 0; i < host.rows.size(); ++i)
            if (host.list->item(i)->isSelected()) {
                hidden |= host.list->isRowHidden(i);
                if (host.rows[i].history)
                    history = true;
                else
                    live = true;
            }
        if (hidden || !search->text().isEmpty() || (filter->currentIndex() == 1 && live)) {
            const QSignalBlocker b(filter), s(search);
            filter->setCurrentIndex(history ? (live ? 5 : 1) : 0);
            search->clear();
        }
    }
    filterRows();
    const auto *item = host.list->currentItem();
    if (item && item->isSelected())
        host.list->scrollToItem(item);
}
void Studio::stationMenu(QPoint position) {
    if (host.busy || host.dragging)
        return;
    const auto ids = host.ids();
    QMenu menu;
    if (!ids.isEmpty()) {
        bool pinned = true, starred = true, archived = true;
        QSet<QString> groups;
        for (const auto &row : host.rows)
            if (ids.contains(row.id)) {
                pinned &= row.pinned;
                starred &= row.starred;
                archived &= row.history;
                groups.insert(row.batch);
            }
        menu.addAction(glyph("star"), starred ? "取消收藏" : "收藏", this,
                       [this, starred] { host.changeMark(Shelf::Starred, !starred); });
        menu.addAction(glyph("pin"), pinned ? "取消固定" : "固定到小窗顶部", this,
                       [this, pinned] { host.changeMark(Shelf::Pinned, !pinned); });
        menu.addAction(glyph("history"), archived ? "移回暂存" : "移至历史", this,
                       [this, archived] { host.archiveSelected(!archived); });
        menu.addAction("选择同批文件", this, [this, groups] {
            QStringList selected;
            for (int i = 0; i < host.rows.size(); ++i)
                if (groups.contains(host.rows[i].batch) && !host.list->isRowHidden(i))
                    selected << host.rows[i].id;
            host.select(selected);
        });
        if (ids.size() == 1) {
            menu.addAction("打开所在目录", this, [this, ids] {
                try {
                    auto path = host.store.paths(ids).first();
                    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
                } catch (const std::exception &e) {
                    host.warn(QString::fromUtf8(e.what()));
                }
            });
            auto it = std::find_if(host.rows.cbegin(), host.rows.cend(),
                                   [&](const Item &row) { return row.id == ids.first(); });
            if (it != host.rows.cend() && it->reference())
                menu.addAction("另建独立副本", this, [this, ids] {
                    try {
                        host.addFiles(host.store.paths(ids), {}, false, "copy");
                    } catch (const std::exception &e) {
                        host.warn(QString::fromUtf8(e.what()));
                    }
                });
        }
        menu.addSeparator();
        menu.addAction(glyph("parts"), "打包 ZIP", this, [this] { useAction("zip"); });
        menu.addAction(glyph("flow"), "选择工作流", this, [this] { open(2); });
        const auto pinId = QSettings(host.preferences(), QSettings::IniFormat).value("flow/quick").toString();
        if (!pinId.isEmpty())
            menu.addAction("运行常用工作流", this, [this, pinId] { runPreset(pinId); });
        menu.addSeparator();
    }
    menu.addAction(glyph("folder"), "浏览本地文件夹", this, [this] { showBrowser(false); });
    menu.addAction(glyph("chat"), "浏览微信文件", this, [this] { showBrowser(true); });
    menu.addAction(glyph("edge"), "接收条设置", this, [this] {
        host.ensureEdge();
        host.edge->settingsDialog(&host);
    });
    menu.exec(position);
}
void Studio::showBrowser(bool chat) {
    if (host.busy || host.dragging)
        return;
    QDialog d(&host);
    d.setWindowTitle(chat ? "微信文件" : "本地文件夹");
    d.resize(640, 540);
    auto *v = new QVBoxLayout(&d);
    v->setContentsMargins(23, 20, 23, 20);
    v->setSpacing(12);
    v->addWidget(labelOf(chat ? "微信已下载文件" : "浏览本机文件", "pageTitle"));
    auto *info = labelOf(chat ? "只读取你指定目录中的文件列表。微信里还没下载的附件，请先点下载。"
                              : "双击文件夹进入，按 Ctrl 或 Shift 可以选择多项。",
                         "caption");
    info->setWordWrap(true);
    v->addWidget(info);
    auto *browser = new LocalBrowser(host.preferences(), chat, &d);
    v->addWidget(browser, 1);
    QStringList chosen;
    browser->receiveFiles = [&](const auto &list, bool) {
        chosen = list;
        d.accept();
    };
    if (chat)
        browser->directoryChanged = [this](const auto &dir) { host.setFolder(dir); };
    browser->open();
    if (d.exec() == QDialog::Accepted && !chosen.isEmpty())
        host.browse(chosen, chat);
}
void Window::openBrowser(bool chat) {
    if (studio)
        studio->showBrowser(chat);
}
void Window::editSettings() {
    if (studio)
        studio->settings();
}
