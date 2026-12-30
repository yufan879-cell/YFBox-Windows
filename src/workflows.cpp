#include "studio.h"
#include "window.h"
#include "choice.h"

namespace {
QString stepName(const QString &op) {
    if (op == "reports")
        return "保留原件，转换 Word 报告";
    if (op == "natural")
        return "按名称自然排序";
    if (op == "group-check")
        return "附加重复内容清单";
    if (op == "wechat-check")
        return "核对微信附件完整性";
    return Pipeline::label(op);
}
QList<Pipeline::Flow> loadFlows(const QString &settings) {
    auto all = Pipeline::presets();
    QSettings prefs(settings, QSettings::IniFormat);
    prefs.beginGroup("customFlows");
    for (const auto &key : prefs.childKeys().mid(0, 64)) {
        if (QUuid(key).isNull())
            continue;
        try {
            auto flow = Pipeline::parseFlow(prefs.value(key).toByteArray());
            flow.key = key;
            all << flow;
        } catch (const std::exception &) {
        }
    }
    return all;
}
QString quickKey(const Window &host) {
    QSettings prefs(host.preferences(), QSettings::IniFormat);
    return prefs.value("flow/quick").toString();
}
} // namespace
void Studio::workflows(QVBoxLayout *layout) {
    auto *row = new QHBoxLayout;
    row->setSpacing(12);
    auto *left = card("whiteCard");
    auto *v = column(left);
    v->setContentsMargins(8, 10, 8, 10);
    flows.list = new QListWidget;
    flows.list->setObjectName("flowPresets");
    flows.list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    flows.list->setTextElideMode(Qt::ElideRight);
    flows.list->setMinimumWidth(174);
    flows.list->setMinimumHeight(292);
    flows.list->setSpacing(2);
    flows.list->setStyleSheet("QListWidget::item{padding:9px 6px;color:#354B6D;border-radius:8px;}"
                              "QListWidget::item:selected{background:#E5EDFF;color:#144CC9;font-weight:600;}"
                              "QListWidget::item:hover:!selected{background:#F3F7FE;}");
    v->addWidget(flows.list, 1);
    button(v, "新建工作流", "plus", "accent", [this] { editFlow({}); });
    row->addWidget(left, 4);
    auto *right = card();
    auto *detail = column(right);
    detail->setSpacing(12);
    flows.name = labelOf("", "title");
    flows.name->setWordWrap(true);
    detail->addWidget(flows.name);
    flows.detail = labelOf("", "caption");
    flows.detail->setWordWrap(true);
    detail->addWidget(flows.detail);
    flows.outline = labelOf("", "captionStrong");
    flows.outline->setWordWrap(true);
    flows.outline->setAlignment(Qt::AlignTop);
    detail->addWidget(flows.outline);
    detail->addStretch();
    flows.selection = labelOf("", "hint");
    flows.selection->setWordWrap(true);
    detail->addWidget(flows.selection);
    auto *controls = new QHBoxLayout;
    button(controls, "编辑", "edit", "flat", [this] {
        const int index = flows.list->currentRow();
        if (index >= 0)
            editFlow(flows.entries[index]);
    });
    flows.pin = button(controls, "设为常用", "star", "flat", [this] {
        const auto i = flows.list->currentRow();
        if (i < 0)
            return;
        auto key = flows.entries[i].key;
        QSettings settings(host.preferences(), QSettings::IniFormat);
        settings.setValue("flow/quick", quickKey(host) == key ? QString() : key);
        settings.sync();
        showFlow();
    });
    flows.deleteFlow = button(controls, "删除", {}, "danger", [this] {
        const int index = flows.list->currentRow();
        if (index < 0 || flows.entries[index].builtin)
            return;
        if (QMessageBox::question(&host, "删除工作流", "只删除此自定义预设。磁盘中的文件不会改变。",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        QSettings prefs(host.preferences(), QSettings::IniFormat);
        const auto key = flows.entries[index].key;
        prefs.remove("customFlows/" + key);
        if (quickKey(host) == key)
            prefs.remove("flow/quick");
        prefs.sync();
        fillFlows();
    });
    controls->addStretch();
    detail->addLayout(controls);
    flows.run = button(detail, "预览并运行", "play", "primary", [this] {
        const int i = flows.list->currentRow();
        if (i >= 0)
            runFlow(flows.entries[i]);
    });
    row->addWidget(right, 6);
    layout->addLayout(row, 1);
    auto *bottom = new QHBoxLayout;
    button(bottom, "导入 JSON", "folder", "light", [this] { importFlow(); });
    button(bottom, "导出 JSON", {}, "light", [this] { exportFlow(); });
    bottom->addStretch();
    bottom->addWidget(labelOf("本机执行  ·  不自动发送", "hint"));
    layout->addLayout(bottom);
    connect(flows.list, &QListWidget::currentRowChanged, this, [this] { showFlow(); });
    fillFlows();
}
void Studio::fillFlows() {
    flows.entries = loadFlows(host.preferences());
    flows.list->clear();
    for (const auto &flow : flows.entries) {
        auto *entry = new QListWidgetItem(flow.name, flows.list);
        entry->setToolTip(Qt::convertFromPlainText(flow.name + "\n" + flow.detail));
        if (!flow.builtin)
            entry->setIcon(glyph("flow", "#2C957A"));
    }
    flows.list->setCurrentRow(0);
}
void Studio::showFlow() {
    const int i = flows.list->currentRow();
    if (i < 0 || i >= flows.entries.size())
        return;
    const auto &flow = flows.entries[i];
    flows.name->setText(flow.name);
    flows.detail->setText(flow.detail.isEmpty() ? "自定义工作流" : flow.detail);
    flows.deleteFlow->setVisible(!flow.builtin);
    flows.pin->setText(quickKey(host) == flow.key ? "取消常用" : "设为常用");
    const auto files = host.selectedPaths();
    QString issue;
    QStringList labels;
    bool first = true;
    for (const auto &s : flow.steps) {
        const auto step = s.toObject();
        if (!step.value("enabled").toBool(true))
            continue;
        const auto op = step.value("op").toString();
        labels << QString("%1     %2").arg(labels.size() + 1, 2, 10, QChar('0')).arg(stepName(op));
        if (first && !files.isEmpty() && !Pipeline::label(op).isEmpty()) {
            issue = Pipeline::issue(op, files);
            first = false;
        } else if (!Pipeline::label(op).isEmpty() && Pipeline::requiresPack(op, {}) && !Pipeline::hasPack()) {
            issue = "需要扩展组件，请在「组件」查看详情。";
        }
    }
    flows.outline->setText(labels.join("\n\n"));
    const auto note =
        issue.isEmpty()
            ? (files.isEmpty()
                   ? QString("请先添加或选择文件。")
                   : QString("已选 %1 项  ·  %2").arg(files.size()).arg(QFileInfo(files.first()).fileName()))
            : issue;
    flows.selection->setText(flows.selection->fontMetrics().elidedText(note, Qt::ElideMiddle, 340));
    flows.run->setEnabled(issue.isEmpty() && !files.isEmpty());
}
void Studio::runFlow(const Pipeline::Flow &flow) {
    if (host.busy || host.dragging || host.ids().isEmpty())
        return;
    try {
        const auto preview = Pipeline::preview(flow, host.selectedPaths());
        QDialog d(&host);
        d.setWindowTitle("运行前预览");
        d.setMinimumWidth(430);
        auto *v = column(&d);
        v->addWidget(labelOf(flow.name, "title"));
        auto *summary = new QPlainTextEdit(preview);
        summary->setReadOnly(true);
        summary->setMinimumHeight(245);
        v->addWidget(summary, 1);
        auto *bar = new QHBoxLayout;
        bar->addStretch();
        auto *no = actionButton("返回");
        auto *yes = actionButton("开始运行", "play", "primary");
        bar->addWidget(no);
        bar->addWidget(yes);
        v->addLayout(bar);
        connect(no, &QPushButton::clicked, &d, &QDialog::reject);
        connect(yes, &QPushButton::clicked, &d, &QDialog::accept);
        no->setFocus();
        if (d.exec() == QDialog::Accepted)
            host.launchFlow(flow);
    } catch (const std::exception &e) {
        host.warn(QString::fromUtf8(e.what()));
    }
}
void Studio::runPreset(const QString &key) {
    for (const auto &f : loadFlows(host.preferences()))
        if (f.key == key) {
            runFlow(f);
            return;
        }
    host.feedback("没有找到常用工作流。", "attention");
}
void Studio::saveCustom(Pipeline::Flow flow) {
    try {
        auto verified = Pipeline::parseFlow(Pipeline::serialize(flow));
        if (!flow.builtin && !QUuid(flow.key).isNull())
            verified.key = flow.key;
        QSettings settings(host.preferences(), QSettings::IniFormat);
        if (flows.entries.size() >= 73 && !settings.contains("customFlows/" + verified.key))
            throw std::runtime_error("最多保留 64 个自定义预设。");
        settings.setValue("customFlows/" + verified.key, Pipeline::serialize(verified));
        settings.sync();
        if (settings.status() != QSettings::NoError)
            throw std::runtime_error("无法保存工作流。");
        fillFlows();
        for (int i = 0; i < flows.entries.size(); ++i)
            if (flows.entries[i].key == verified.key)
                flows.list->setCurrentRow(i);
        host.feedback("已保存自定义工作流。", "success");
    } catch (const std::exception &e) {
        host.warn(QString::fromUtf8(e.what()));
    }
}
void Studio::importFlow() {
    const auto path = QFileDialog::getOpenFileName(&host, "导入工作流", {}, "YF box 工作流 (*.json)");
    if (path.isEmpty())
        return;
    try {
        QFile file(path);
        if (!file.open(QFile::ReadOnly))
            throw std::runtime_error("无法读取选中的文件。");
        editFlow(Pipeline::parseFlow(file.read(65537)));
    } catch (const std::exception &e) {
        host.warn(QString::fromUtf8(e.what()));
    }
}
void Studio::exportFlow() {
    if (flows.list->currentRow() < 0)
        return;
    const auto flow = flows.entries[flows.list->currentRow()];
    auto path =
        QFileDialog::getSaveFileName(&host, "导出工作流", flow.name + ".json", "YF box 工作流 (*.json)");
    if (path.isEmpty())
        return;
    if (!path.endsWith(".json", Qt::CaseInsensitive))
        path += ".json";
    QFile file(path);
    const auto bytes = Pipeline::serialize(flow);
    if (!file.open(QFile::NewOnly | QFile::WriteOnly) || file.write(bytes) != bytes.size() || !file.flush())
        host.warn("文件已存在或目录不可写，请另选名称。");
    else
        host.feedback("已保存 JSON，只包含工作流设置。", "success");
}
void Studio::editFlow(Pipeline::Flow source) {
    QDialog d(&host);
    d.setWindowTitle(source.builtin ? "另存为自定义工作流" : "编辑工作流");
    d.resize(614, 575);
    auto *layout = column(&d);
    auto *name = new QLineEdit(source.builtin ? source.name + " 副本" : source.name);
    name->setMaxLength(38);
    name->setPlaceholderText("输入工作流名称");
    layout->addWidget(name);
    auto *description = new QLineEdit(source.detail);
    description->setPlaceholderText("一句话说明用途（可选）");
    description->setMaxLength(160);
    layout->addWidget(description);
    auto *line = new QHBoxLayout;
    auto *kinds = new ChoiceBox;
    kinds->addItem("按名称自然排序", "natural");
    for (const auto &a : Pipeline::actions())
        kinds->addItem(a.group + "  ·  " + a.title, a.key);
    kinds->addItem("保留原件并转换报告", "reports");
    kinds->addItem("附加重复内容清单", "group-check");
    kinds->addItem("核对微信附件", "wechat-check");
    line->addWidget(kinds, 1);
    auto *add = actionButton("添加步骤", "plus", "accent");
    line->addWidget(add);
    layout->addLayout(line);
    auto *list = new QListWidget;
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);
    list->setStyleSheet("QListWidget::item{color:#2B4666;padding:6px 7px;border-radius:7px;}"
                        "QListWidget::item:selected{background:#EBF2FF;color:#1F56C6;}");
    auto append = [&](QJsonObject obj) {
        auto *item = new QListWidgetItem(stepName(obj.value("op").toString()), list);
        item->setCheckState(obj.value("enabled").toBool(true) ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, obj);
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
        list->setCurrentItem(item);
    };
    for (const auto &s : source.steps)
        append(s.toObject());
    layout->addWidget(list, 1);
    auto *caption = new QHBoxLayout;
    caption->addWidget(labelOf("拖动步骤可排序，取消勾选可临时跳过。", "hint"), 1);
    auto *remove = actionButton("移除步骤", {}, "flat");
    caption->addWidget(remove);
    layout->addLayout(caption);
    auto *params = card();
    auto *form = new QFormLayout(params);
    auto *leaf = new QLineEdit;
    leaf->setPlaceholderText("可用 {当前日期}，留空自动命名");
    leaf->setMaxLength(120);
    form->addRow("输出名称", leaf);
    auto *range = new QLineEdit;
    range->setPlaceholderText("例如 3,1-2,5");
    form->addRow("选取页码", range);
    auto *config = new QHBoxLayout;
    auto *size = new NumberBox;
    size->setRange(0, 7680);
    size->setSingleStep(160);
    size->setSuffix(" px");
    size->setSpecialValueText("默认尺寸");
    auto *quality = new NumberBox;
    quality->setRange(10, 100);
    quality->setSuffix(" %");
    quality->setPrefix("画质 ");
    auto *numbers = new QCheckBox("编号或页码");
    config->addWidget(size);
    config->addWidget(quality);
    config->addWidget(numbers);
    form->addRow("常用参数", config);
    layout->addWidget(params);
    bool syncing = false;
    auto update = [&] {
        QScopedValueRollback<bool> blocking(syncing, true);
        const auto *item = list->currentItem();
        params->setEnabled(item);
        if (!item) {
            leaf->clear();
            range->clear();
            return;
        }
        auto step = item->data(Qt::UserRole).toJsonObject();
        const auto op = step.value("op").toString();
        leaf->setText(step.value("name").toString());
        leaf->setEnabled(!Pipeline::label(op).isEmpty());
        range->setText(step.value("pages").toString());
        range->setEnabled(op == "merge" || op == "pages" || op == "split" || op.startsWith("pdf-"));
        size->setValue(step.value("edge").toInt());
        size->setEnabled(op.startsWith("image-") || op.startsWith("video-") || op == "stitch" || op == "scan");
        quality->setValue(step.value("quality").toInt(88));
        quality->setEnabled(
            QStringList{"image-jpg", "image-avif", "image-webp", "pdf-jpg", "exam", "pdf-small", "merge"}
                .contains(op));
        numbers->setChecked(step.value("number").toBool());
        numbers->setEnabled(
            QStringList{"zip", "organize", "merge", "exam", "pages", "pdf-small", "pdf-optimize"}.contains(op));
    };
    auto storeValue = [&](QString key, QJsonValue value) {
        auto *item = list->currentItem();
        if (syncing || !item)
            return;
        auto step = item->data(Qt::UserRole).toJsonObject();
        step[key] = value;
        item->setData(Qt::UserRole, step);
    };
    connect(list, &QListWidget::currentRowChanged, &d, update);
    connect(leaf, &QLineEdit::textEdited, &d, [&](QString s) { storeValue("name", s.trimmed()); });
    connect(range, &QLineEdit::textEdited, &d, [&](QString s) { storeValue("pages", s.trimmed()); });
    connect(size, &QSpinBox::valueChanged, &d, [&](int v) { storeValue("edge", v); });
    connect(quality, &QSpinBox::valueChanged, &d, [&](int v) { storeValue("quality", v); });
    connect(numbers, &QCheckBox::toggled, &d, [&](bool b) { storeValue("number", b); });
    connect(add, &QPushButton::clicked, &d, [&] {
        if (list->count() < 10)
            append({{"op", kinds->currentData().toString()}});
    });
    connect(remove, &QPushButton::clicked, &d, [&] {
        delete list->takeItem(list->currentRow());
        update();
    });
    update();
    auto *bottom = new QHBoxLayout;
    auto *error = labelOf("仅使用内置步骤，最多 10 步。", "hint");
    error->setWordWrap(true);
    bottom->addWidget(error, 1);
    auto *cancel = actionButton("取消"), *save = actionButton("保存", {}, "primary");
    bottom->addWidget(cancel);
    bottom->addWidget(save);
    layout->addLayout(bottom);
    connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    connect(save, &QPushButton::clicked, &d, [&] {
        source.name = name->text().trimmed();
        source.detail = description->text().trimmed();
        source.steps = {};
        for (int i = 0; i < list->count(); ++i) {
            auto *row = list->item(i);
            auto obj = row->data(Qt::UserRole).toJsonObject();
            obj["enabled"] = row->checkState() == Qt::Checked;
            source.steps.append(obj);
        }
        try {
            Pipeline::parseFlow(Pipeline::serialize(source));
            d.accept();
        } catch (const std::exception &e) {
            error->setText(QString::fromUtf8(e.what()));
        }
    });
    if (d.exec() == QDialog::Accepted)
        saveCustom(source);
}
