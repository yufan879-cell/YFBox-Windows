#include "studio.h"
#include "window.h"
#include "choice.h"
#include "convert.h"

namespace {
QStringList groupsFor(const QStringList &inputs) {
    QStringList found;
    for (const auto &item : Pipeline::actions()) {
        if (item.group != "整理" && item.group != "PDF" && !found.contains(item.group) &&
            Pipeline::accepts(item.key, inputs))
            found << item.group;
    }
    for (const auto &item : Pipeline::actions())
        if (Pipeline::accepts(item.key, inputs) && !found.contains(item.group))
            found << item.group;
    return found;
}
QStringList inputOrder(QListWidget *files) {
    QStringList ids;
    for (int i = 0; i < files->count(); ++i)
        ids << files->item(i)->data(Qt::UserRole).toString();
    return ids;
}
} // namespace

void Studio::conversion(QVBoxLayout *layout) {
    auto *section = card("whiteCard");
    auto *panel = column(section);
    auto *top = new QHBoxLayout;
    tx.selected = labelOf("输入文件", "captionStrong");
    top->addWidget(tx.selected, 1);
    auto move = [this](int delta) {
        auto *list = tx.files;
        const int old = list->currentRow(), to = old + delta;
        if (old < 0 || to < 0 || to >= list->count())
            return;
        auto *row = list->takeItem(old);
        list->insertItem(to, row);
        list->setCurrentItem(row);
    };
    button(top, "按名称排序", "natural", "flat", [this] {
        QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
        collator.setNumericMode(true);
        QList<QListWidgetItem *> entries;
        while (tx.files->count())
            entries << tx.files->takeItem(0);
        std::stable_sort(entries.begin(), entries.end(),
                         [&](auto *a, auto *b) { return collator.compare(a->text(), b->text()) < 0; });
        for (auto *entry : entries)
            tx.files->addItem(entry);
        tx.files->setCurrentRow(0);
    });
    button(top, "", "up", "flat", [move] { move(-1); })->setToolTip("将当前文件往前移");
    button(top, "", "down", "flat", [move] { move(1); })->setToolTip("将当前文件往后移");
    button(top, "移除", {}, "link", [this] {
        if (tx.files->currentRow() < 0)
            return;
        delete tx.files->takeItem(tx.files->currentRow());
        host.select(inputOrder(tx.files));
    })->setToolTip("只从本次处理列表移除");
    panel->addLayout(top);
    tx.files = new QListWidget;
    tx.files->setObjectName("processOrder");
    tx.files->setMinimumHeight(75);
    tx.files->setSelectionMode(QAbstractItemView::SingleSelection);
    tx.files->setDragDropMode(QAbstractItemView::InternalMove);
    tx.files->setDefaultDropAction(Qt::MoveAction);
    tx.files->setDropIndicatorShown(true);
    tx.files->setToolTip("可拖动文件调整顺序，只影响这次处理。");
    tx.files->setTextElideMode(Qt::ElideMiddle);
    tx.files->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tx.files->setStyleSheet("QListWidget::item{color:#344B69;border:none;padding:6px 8px;border-radius:7px;}"
                            "QListWidget::item:selected{color:#144ECB;background:#E8F0FF;}"
                            "QListWidget::item:hover:!selected{background:#F3F7FE;}");
    panel->addWidget(tx.files, 1);
    tx.empty = new QWidget;
    auto *emptyBox = new QVBoxLayout(tx.empty);
    emptyBox->setContentsMargins(0, 3, 0, 8);
    emptyBox->addStretch();
    auto *picture = new QLabel;
    picture->setPixmap(dropIllustration(94));
    emptyBox->addWidget(picture, 0, Qt::AlignCenter);
    emptyBox->addWidget(labelOf("把要处理的文件拖到这里", "title"), 0, Qt::AlignCenter);
    emptyBox->addWidget(labelOf("支持分次添加，可在列表里拖动排序。", "hint"), 0, Qt::AlignCenter);
    emptyBox->addStretch();
    panel->addWidget(tx.empty, 1);
    layout->addWidget(section, 1);
    auto *settings = card();
    auto *body = column(settings);
    body->setSpacing(11);
    auto *line = new QHBoxLayout;
    tx.group = new ChoiceBox;
    tx.group->setObjectName("category");
    tx.group->setMinimumWidth(116);
    tx.op = new ChoiceBox;
    tx.op->setObjectName("operation");
    tx.op->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    tx.op->setMinimumContentsLength(12);
    line->addWidget(labelOf("处理类型", "captionStrong"));
    line->addSpacing(4);
    line->addWidget(tx.group);
    line->addWidget(tx.op, 1);
    body->addLayout(line);
    tx.how = labelOf("", "hint");
    tx.how->setWordWrap(true);
    body->addWidget(tx.how);
    auto *nameLine = new QHBoxLayout;
    nameLine->addWidget(labelOf("文件名称", "captionStrong"));
    nameLine->addSpacing(4);
    tx.name = new QLineEdit;
    tx.name->setObjectName("outputName");
    tx.name->setPlaceholderText("可选，留空自动命名");
    tx.name->setMaxLength(150);
    tx.name->setClearButtonEnabled(true);
    nameLine->addWidget(tx.name, 1);
    body->addLayout(nameLine);
    auto makeSpin = [](int min, int max, int value, QString suffix) {
        auto *spin = new NumberBox;
        spin->setRange(min, max);
        spin->setValue(value);
        spin->setSuffix(suffix);
        spin->setMinimumWidth(78);
        return spin;
    };
    tx.range = new QLineEdit;
    tx.range->setObjectName("pageRange");
    tx.range->setMaxLength(512);
    tx.range->setPlaceholderText("全部页面。也可输入 3,1-2,5");
    tx.quality = makeSpin(10, 100, 88, " %");
    tx.edge = makeSpin(0, 7680, 0, " px");
    tx.edge->setSpecialValueText("默认");
    tx.edge->setSingleStep(160);
    tx.edge->setToolTip("默认不放大图片。视频默认长边 1280。");
    tx.rotate = new ChoiceBox;
    tx.rotate->addItems({"不旋转", "90°", "180°", "270°"});
    tx.rotate->setMinimumWidth(86);
    tx.crf = makeSpin(16, 38, 25, "");
    tx.crf->setToolTip("数值越高，体积通常越小，画面细节越少。");
    tx.dpi = makeSpin(72, 300, 150, " dpi");
    tx.dpi->setSingleStep(12);
    tx.seconds = makeSpin(1, 30, 5, " 秒");
    tx.start = makeSpin(0, 86400, 0, " 秒");
    tx.kbps = makeSpin(64, 320, 192, " kbps");
    tx.kbps->setSingleStep(32);
    tx.number = new QCheckBox("加连续页码");
    tx.white = new QCheckBox("黑白增强");
    tx.trim = new QCheckBox("裁去白边");
    tx.trim->setChecked(true);
    tx.deskew = new QCheckBox("自动纠偏");
    tx.deskew->setChecked(true);
    tx.horizontal = new QCheckBox("横向拼接");
    auto lineOf = [&]() {
        auto *row = new QHBoxLayout;
        row->setSpacing(10);
        body->addLayout(row);
        return row;
    };
    auto field = [this](QBoxLayout *row, const QString &label, QWidget *input, QStringList tags) {
        auto *container = new QWidget;
        auto *inner = new QHBoxLayout(container);
        inner->setContentsMargins(0, 0, 0, 0);
        inner->setSpacing(5);
        if (!label.isEmpty())
            inner->addWidget(labelOf(label, "caption"));
        inner->addWidget(input, 1);
        row->addWidget(container, 1);
        tx.fields << qMakePair(static_cast<QWidget *>(container), tags);
    };
    auto *range = lineOf();
    field(range, "选取页码", tx.range, {"pdf-*", "merge", "pages", "split"});
    auto *adjust = lineOf();
    field(adjust, "长边", tx.edge, {"image-*", "video-*", "stitch", "scan"});
    field(adjust, "旋转", tx.rotate, {"image-*", "pdf-rotate"});
    field(adjust, "画质", tx.quality,
          {"image-jpg", "image-avif", "image-webp", "pdf-jpg", "pdf-small", "exam", "merge"});
    field(adjust, "分辨率", tx.dpi, {"pdf-png", "pdf-jpg", "pdf-small", "pdf-ocr"});
    field(adjust, "压缩值", tx.crf, {"video-mp4", "video-mov", "video-mkv", "video-webm", "video-small"});
    field(adjust, "码率", tx.kbps, {"audio-mp3", "audio-ogg", "audio-m4a", "audio-aac", "audio-opus"});
    field(adjust, "起始", tx.start, {"frame", "video-gif"});
    field(adjust, "时长", tx.seconds, {"video-gif"});
    auto *checks = lineOf();
    field(checks, "", tx.number, {"merge", "pages", "exam", "pdf-small", "pdf-optimize", "zip", "organize"});
    field(checks, "", tx.white, {"exam", "scan"});
    field(checks, "", tx.trim, {"exam", "scan"});
    field(checks, "", tx.deskew, {"exam", "scan"});
    field(checks, "", tx.horizontal, {"stitch"});
    layout->addWidget(settings);
    auto *bottom = new QHBoxLayout;
    tx.note = labelOf("", "hint");
    tx.note->setWordWrap(true);
    tx.note->setMinimumWidth(120);
    bottom->addWidget(tx.note, 1);
    button(bottom, "组件", {}, "flat", [this] { open(5); });
    tx.run = button(bottom, "开始处理", "play", "primary", [this] { runAction(); });
    tx.run->setMinimumWidth(132);
    layout->addLayout(bottom);
    connect(tx.group, &QComboBox::currentIndexChanged, this, [this] {
        if (!updating)
            listActions();
    });
    connect(tx.op, &QComboBox::currentIndexChanged, this, [this] { actionChanged(); });
}
void Studio::refreshFiles() {
    const auto ids = host.ids();
    auto previous = inputOrder(tx.files);
    if (ids.size() != previous.size() ||
        QSet<QString>(ids.cbegin(), ids.cend()) != QSet<QString>(previous.cbegin(), previous.cend())) {
        tx.files->clear();
        for (int i = 0; i < host.rows.size(); ++i) {
            const auto &entry = host.rows[i];
            if (!ids.contains(entry.id))
                continue;
            auto *row =
                new QListWidgetItem(glyph(Inbox::category(entry.path) == "图片" ? "photo" : "doc", "#3265D1"),
                                    QFileInfo(entry.path).fileName(), tx.files);
            row->setData(Qt::UserRole, entry.id);
            row->setToolTip(Qt::convertFromPlainText(QDir::toNativeSeparators(entry.path)));
        }
        if (tx.files->count())
            tx.files->setCurrentRow(0);
    }
    tx.selected->setText(ids.isEmpty() ? "输入文件"
                                       : QString("输入顺序  ·  %1 项  ·  可拖动排序").arg(ids.size()));
    tx.files->setVisible(!ids.isEmpty());
    tx.empty->setVisible(ids.isEmpty());
    const auto paths = host.selectedPaths();
    auto groups = groupsFor(paths);
    QSignalBlocker hold(tx.group);
    QString group = tx.group->currentText();
    const bool newSelection = tx.group->property("keys").toStringList() != ids;
    if (newSelection && !groups.isEmpty())
        group = groups.first();
    tx.group->setProperty("keys", ids);
    if (!tx.preferred.isEmpty())
        for (const auto &a : Pipeline::actions())
            if (a.key == tx.preferred)
                group = a.group;
    tx.group->clear();
    tx.group->addItems(groups);
    if (groups.contains(group))
        tx.group->setCurrentText(group);
}
void Studio::listActions() {
    const auto paths = host.selectedPaths();
    const auto chosen = tx.preferred.isEmpty() ? tx.op->currentData().toString() : tx.preferred;
    tx.preferred.clear();
    QSignalBlocker hold(tx.op);
    tx.op->clear();
    for (const auto &a : Pipeline::actions()) {
        if (a.group != tx.group->currentText() || !Pipeline::accepts(a.key, paths))
            continue;
        const bool needs = Pipeline::requiresPack(a.key, paths) && !Pipeline::hasPack();
        tx.op->addItem(a.title + (needs ? "  ·  需组件" : ""), a.key);
        tx.op->setItemData(tx.op->count() - 1, a.detail, Qt::ToolTipRole);
    }
    if (tx.op->findData(chosen) >= 0)
        tx.op->setCurrentIndex(tx.op->findData(chosen));
    actionChanged();
}
void Studio::actionChanged() {
    const auto key = tx.op->currentData().toString();
    tx.how->setText(tx.op->currentData(Qt::ToolTipRole).toString());
    for (auto &pair : tx.fields) {
        bool show = false;
        for (const auto &tag : pair.second)
            if (tag == key || (tag.endsWith('*') && key.startsWith(tag.chopped(1))))
                show = true;
        pair.first->setVisible(show);
    }
    if (key == "pdf-rotate" && tx.rotate->currentIndex() == 0)
        tx.rotate->setCurrentIndex(1);
    tx.number->setText(key == "zip" || key == "organize" ? "给文件编号" : "加连续页码");
    const auto files = host.selectedPaths();
    const auto issue = files.isEmpty() ? QString("先选取输入文件。") : Pipeline::issue(key, files);
    tx.note->setText(issue.isEmpty() ? "完成后回到文件站，原件不会被覆盖。" : issue);
    tx.run->setEnabled(issue.isEmpty() && !key.isEmpty());
}
void Studio::runAction() {
    const auto key = tx.op->currentData().toString();
    auto ids = inputOrder(tx.files);
    if (ids.isEmpty() || key.isEmpty() || host.busy)
        return;
    QJsonObject options{{"name", tx.name->text().trimmed()}};
    auto add = [&](const QString &name, QWidget *field, const QJsonValue &value) {
        if (field->isVisibleTo(tx.group->window()))
            options.insert(name, value);
    };
    add("quality", tx.quality, tx.quality->value());
    add("dpi", tx.dpi, tx.dpi->value());
    add("edge", tx.edge, tx.edge->value());
    add("rotate", tx.rotate, tx.rotate->currentIndex() * 90);
    add("bitrate", tx.kbps, tx.kbps->value());
    add("seconds", tx.seconds, tx.seconds->value());
    add("offset", tx.start, tx.start->value());
    add("crf", tx.crf, tx.crf->value());
    add("pages", tx.range, tx.range->text().trimmed());
    add("number", tx.number, tx.number->isChecked());
    add("white", tx.white, tx.white->isChecked());
    add("trim", tx.trim, tx.trim->isChecked());
    add("deskew", tx.deskew, tx.deskew->isChecked());
    add("horizontal", tx.horizontal, tx.horizontal->isChecked());
    host.applyJob(key, options, ids);
}
void Studio::useAction(const QString &op) {
    tx.preferred = op;
    open(1);
}
