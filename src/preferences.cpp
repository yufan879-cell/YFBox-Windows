#include "studio.h"
#include "window.h"
#include "edge.h"
#include "choice.h"
#include "support.h"
#include "convert.h"
#include "cache_dialog.h"
#include <algorithm>

namespace {
QString autoStartCommand() {
    auto command = "\"" + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + "\"";
    if (QCoreApplication::arguments().contains("--portable"))
        command += " --portable";
    return command;
}
#ifdef Q_OS_WIN
const QString runLocation =
    QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
#endif
} // namespace
void Studio::settings() {
    if (host.busy || host.dragging)
        return;
    host.ensureEdge();
    QDialog dlg(&host);
    dlg.setWindowTitle("设置");
    auto *v = column(&dlg);
    v->setContentsMargins(22, 20, 22, 20);
    v->setSpacing(12);
    v->addWidget(labelOf("设置", "pageTitle"));
    auto *station = card();
    auto *inner = column(station);
    auto *refs = new QCheckBox("普通本地文件仅保存原件引用");
    refs->setChecked(host.references);
    inner->addWidget(refs);
    auto *hint = labelOf("关闭后新加入的文件会创建副本。截图、微信、临时目录和下载文件始终保存副本。移动或修改"
                         "原件后，引用需要重新添加。",
                         "hint");
    hint->setWordWrap(true);
    inner->addWidget(hint);
    auto *shots = new QCheckBox("自动暂存剪贴板中的新图片");
    shots->setChecked(host.autoShots);
    inner->addWidget(shots);
    auto *privacy = labelOf("默认关闭。开启后，微信截图、Win + Shift + S "
                            "及其他应用复制的独立图片会保存在本机，包括可能含隐私的图片。",
                            "hint");
    privacy->setWordWrap(true);
    inner->addWidget(privacy);
#ifdef Q_OS_WIN
    auto *assist = new QCheckBox("微信单文件辅助下载（实验功能）");
    assist->setChecked(host.chatCapture.active());
    inner->addWidget(assist);
    auto *description = labelOf(
        "只在拖入一个未下载的附件时尝试。若微信未提供拖动起点或可识别的下载按钮，请在微信内手动下载。", "hint");
    description->setWordWrap(true);
    inner->addWidget(description);
#endif
    auto *boot = new QCheckBox("登录 Windows 后自动启动");
#ifdef Q_OS_WIN
    QSettings startup(runLocation, QSettings::NativeFormat);
    const auto current = startup.value("YFBox").toString();
    boot->setChecked(current == autoStartCommand());
    boot->setEnabled(current.isEmpty() || current == autoStartCommand());
    if (!boot->isEnabled())
        boot->setToolTip("已存在其他位置的 YFBox 启动项，不会覆盖。");
#else
    boot->setEnabled(false);
#endif
    inner->addWidget(boot);
    v->addWidget(station);
    auto *options = new QHBoxLayout;
    auto *look = actionButton("接收条外观", "edge");
    auto *shortcut = actionButton("唤出快捷键");
    auto *folder = actionButton("微信目录", "chat");
    for (auto *b : {look, shortcut, folder})
        options->addWidget(b);
    v->addLayout(options);
    connect(look, &QPushButton::clicked, &dlg, [&] { host.edge->settingsDialog(&dlg); });
#ifdef Q_OS_WIN
    connect(shortcut, &QPushButton::clicked, &dlg, [&] { host.shortcutDialog(); });
#endif
    connect(folder, &QPushButton::clicked, &dlg, [&] { showBrowser(true); });
    auto *source = labelOf("文件站数据  " + QDir::toNativeSeparators(host.store.root()), "hint");
    source->setTextInteractionFlags(Qt::TextSelectableByMouse);
    source->setWordWrap(true);
    source->setToolTip(Qt::convertFromPlainText(QDir::toNativeSeparators(host.store.root())));
    source->setText(source->fontMetrics().elidedText(source->text(), Qt::ElideMiddle, 432));
    v->addWidget(source);
    auto *line = new QHBoxLayout;
    auto *cancel = actionButton("取消");
    auto *save = actionButton("保存", {}, "primary");
    line->addWidget(labelOf("YF Lab  ·  0.5.1 Beta  ·  功能永久免费", "hint"));
    line->addStretch();
    line->addWidget(cancel);
    line->addWidget(save);
    v->addLayout(line);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dlg, [&] {
        if (shots->isChecked() && !host.autoShots) {
            if (QMessageBox::question(
                    &dlg, "开启自动暂存",
                    "开启后，新复制的独立图片会自动保存到文件站，包括敏感截图。可随时回来关闭。确认开启吗？",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
        }
#ifdef Q_OS_WIN
        if (assist->isChecked() && !host.chatCapture.active()) {
            const auto helper = QDir(QCoreApplication::applicationDirPath()).filePath("YFBoxAssist.exe");
            if (!QFileInfo(helper).isFile()) {
                QMessageBox::warning(&dlg, "下载辅助", "未找到配套下载助手，请重新解压便携包。");
                return;
            }
            if (QMessageBox::question(
                    &dlg, "启用微信单文件辅助下载",
                    "开启后，YF box 接收 Windows 的拖放开始和结束通知，临时记录前台微信的拖动起点。"
                    "仅当你拖入单个尚未下载的微信文件，且签名、位置、完整文件名和唯一下载按钮同时匹配时，"
                    "尝试调用一次该按钮。不会模拟键鼠或发送消息。可随时关闭。继续吗？",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
        }
        if (boot->isEnabled() && boot->isChecked() != (current == autoStartCommand())) {
            startup.sync();
            if (startup.value("YFBox").toString() != current) {
                QMessageBox::warning(&dlg, "自动启动", "启动项已由其他程序变更，未写入。");
                return;
            }
            if (boot->isChecked())
                startup.setValue("YFBox", autoStartCommand());
            else
                startup.remove("YFBox");
            startup.sync();
            if (startup.status() != QSettings::NoError) {
                QMessageBox::warning(&dlg, "自动启动", "无法更新当前用户的启动项。");
                return;
            }
        }
#endif
        QSettings config(host.preferences(), QSettings::IniFormat);
#ifdef Q_OS_WIN
        if (!host.chatCapture.enable(assist->isChecked())) {
            QMessageBox::warning(&dlg, "下载辅助", "Windows 无法提供拖放通知。请手动下载后拖入。");
            return;
        }
        if (!assist->isChecked() && host.downloadHelper)
            host.downloadHelper->kill();
        config.setValue("wechat/assist", assist->isChecked());
#endif
        config.setValue("station/references", refs->isChecked());
        config.setValue("station/autoShots", shots->isChecked());
        config.sync();
        if (config.status() != QSettings::NoError) {
            QMessageBox::warning(&dlg, "保存失败", "无法更新本机设置。");
            return;
        }
        host.references = refs->isChecked();
        host.autoShots = shots->isChecked();
        host.setupAutoShots();
        dlg.accept();
    });
    dlg.resize(486, dlg.sizeHint().height());
    if (dlg.exec() == QDialog::Accepted)
        host.feedback("已保存本机设置。", "success");
}
void Studio::temporary(QVBoxLayout *layout) {
    auto *section = card();
    auto *v = column(section);
    auto *row = new QHBoxLayout;
    row->addWidget(labelOf("副本保管时间", "captionStrong"));
    row->addStretch();
    copies.hours = new ChoiceBox;
    copies.hours->addItems({"长期保留，手动清理", "1 小时", "24 小时", "7 天"});
    copies.hours->setCurrentIndex(qMax(0, int(QList<int>{0, 1, 24, 168}.indexOf(host.retentionHours))));
    copies.hours->setMinimumWidth(183);
    row->addWidget(copies.hours);
    v->addLayout(row);
    auto *note = labelOf(
        "仅在后台空闲时检查到期副本。固定、收藏、已复制分享和当前选中项不自动清理。重要结果请先另存。", "hint");
    note->setWordWrap(true);
    v->addWidget(note);
    layout->addWidget(section);
    connect(copies.hours, &QComboBox::activated, this, [this](int index) {
        const int hours = QList<int>{0, 1, 24, 168}.at(index);
        if (hours == host.retentionHours)
            return;
        const int before = QList<int>{0, 1, 24, 168}.indexOf(host.retentionHours);
        if (hours &&
            QMessageBox::question(
                &host, "自动清理副本",
                QString(
                    "现有和今后创建的未受保护副本，超过 %1 小时将在后台移入回收站，包括转换结果。确认开启吗？")
                    .arg(hours),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            copies.hours->setCurrentIndex(qMax(0, before));
            return;
        }
        QSettings prefs(host.preferences(), QSettings::IniFormat);
        prefs.setValue("station/retention", hours);
        prefs.sync();
        if (prefs.status() != QSettings::NoError) {
            copies.hours->setCurrentIndex(qMax(0, before));
            host.warn("保管设置无法更新。");
            return;
        }
        host.retentionHours = hours;
        host.expiryPaused = false;
        if (hours)
            host.expiryTimer.start();
        else
            host.expiryTimer.stop();
        listCopies();
    });
    auto *bar = new QHBoxLayout;
    copies.summary = labelOf("", "captionStrong");
    bar->addWidget(copies.summary, 1);
    copies.filter = new ChoiceBox;
    copies.filter->addItems({"全部副本", "微信与附件", "截图", "转换结果", "已保护", "可清理"});
    copies.filter->setFixedWidth(126);
    bar->addWidget(copies.filter);
    layout->addLayout(bar);
    copies.list = new FileList(this);
    copies.list->setObjectName("ownedCopies");
    copies.list->setMinimumHeight(170);
    layout->addWidget(copies.list, 1);
    connect(copies.filter, &QComboBox::currentIndexChanged, this, [this] { listCopies(); });
    auto sync = [this] {
        QStringList selection;
        for (auto *entry : copies.list->selectedItems())
            selection << entry->data(Qt::UserRole).toString();
        host.select(selection);
    };
    copies.list->dragOut = [this, sync] {
        sync();
        host.sendOut(true, copies.list);
    };
    auto *actions = new QHBoxLayout;
    button(actions, "全选", {}, "link", [this] { copies.list->selectAll(); });
    button(actions, "仅选可清理项", {}, "flat", [this] {
        for (int i = 0; i < copies.list->count(); ++i) {
            auto *row = copies.list->item(i);
            row->setSelected(row->data(Qt::UserRole + 3).toBool());
        }
    });
    actions->addStretch();
    button(actions, "文件站查看", {}, "light", [this, sync] {
        sync();
        open(0);
    });
    button(actions, "另存", "folder", "light", [this, sync] {
        sync();
        host.exportTo();
    });
    button(actions, "清理所选", "bin", "danger", [this, sync] {
        sync();
        host.trash();
    });
    layout->addLayout(actions);
}
void Studio::listCopies() {
    if (!copies.list)
        return;
    copies.list->clear();
    const int filter = copies.filter->currentIndex();
    qint64 bytes = 0;
    for (int i = host.rows.size() - 1; i >= 0; --i) {
        const auto &it = host.rows[i];
        if (it.reference())
            continue;
        const bool protectedRow = it.protectedItem() || it.shared;
        if ((filter == 1 && it.kind != "wechat" && it.kind != "stream") ||
            (filter == 2 && it.kind != "shot" && it.kind != "bitmap") || (filter == 3 && it.kind != "result") ||
            (filter == 4 && !protectedRow) || (filter == 5 && protectedRow))
            continue;
        auto *row = host.list->item(i)->clone();
        QString when = it.added ? QDateTime::fromMSecsSinceEpoch(it.added).toString("MM-dd HH:mm") : "";
        QString state = it.protectedItem() ? "收藏或固定"
                        : it.shared        ? "已复制或拖出，不自动清理"
                        : host.retentionHours
                            ? QString("到期 %1").arg(
                                  QDateTime::fromMSecsSinceEpoch(it.added + host.retentionHours * 3600000LL)
                                      .toString("MM-dd HH:mm"))
                            : "手动清理";
        row->setData(Qt::UserRole + 1, when + "  ·  " + prettySize(it.bytes) + "  ·  " + state);
        row->setData(Qt::UserRole + 3, !protectedRow);
        copies.list->addItem(row);
        bytes += it.bytes;
    }
    copies.summary->setText(QString("%1 份副本   ·   %2").arg(copies.list->count()).arg(prettySize(bytes)));
}

void Studio::cache(QVBoxLayout *layout) {
#ifdef Q_OS_WIN
    auto *panel = card();
    auto *v = column(panel);
    QStorageInfo system("C:/");
    auto *line = new QHBoxLayout;
    line->addWidget(labelOf("本地磁盘  (C:)", "captionStrong"));
    line->addStretch();
    auto *scan = actionButton("扫描缓存", "clean", "primary");
    line->addWidget(scan);
    v->addLayout(line);
    auto *meter = new QProgressBar;
    meter->setTextVisible(false);
    meter->setRange(0, 100);
    meter->setFixedHeight(7);
    v->addWidget(meter);
    auto *space = labelOf("", "hint");
    v->addWidget(space);
    auto update = [system, space, meter]() mutable {
        system.refresh();
        auto valid = system.isReady() && system.bytesTotal() > 0;
        meter->setVisible(valid);
        if (valid) {
            meter->setValue(int(100 * (1 - system.bytesFree() / double(system.bytesTotal()))));
            space->setText("可用 " + prettySize(system.bytesAvailable()) + "   /   共 " +
                           prettySize(system.bytesTotal()));
        } else
            space->setText("无法获取 C 盘容量。");
    };
    update();
    connect(scan, &QPushButton::clicked, this, [this, update]() mutable {
        showCacheDialog(&host);
        update();
    });
    layout->addWidget(panel);
    info(layout, "图形与浏览器缓存",
         "仅检查 7 天前的图形着色器缓存、Edge 和 Chrome 默认配置中的网页及代码缓存。保留账号、Cookie "
         "与历史记录。",
         "clean", {}, {});
    info(layout, "临时文件",
         "仅检查 24 小时以前带标记的 YF box 转换中间文件。另可选择 30 天前符合条件的 .tmp 文件，默认不选。",
         "history", {}, {});
    info(layout, "保留回收站恢复机会",
         "不扫描桌面、下载、微信目录或文件站。占用中、发生变化、链接或无法移入回收站的文件会跳过。移入回收站不"
         "会立刻释放磁盘空间。",
         "bin", {}, {});
#else
    layout->addWidget(labelOf("仅支持 Windows。"));
#endif
    layout->addStretch();
}
void Studio::components(QVBoxLayout *layout) {
    auto *cardOffice = card("whiteCard");
    auto *v = column(cardOffice);
    auto *line = new QHBoxLayout;
    line->addWidget(labelOf("办公文档转 PDF", "captionStrong"));
    line->addStretch();
    auto *browse = actionButton("选择 LibreOffice", "folder");
    line->addWidget(browse);
    v->addLayout(line);
    engineLabel = labelOf("", "hint");
    engineLabel->setWordWrap(true);
    engineLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(engineLabel);
    connect(browse, &QPushButton::clicked, this, [this] { host.chooseLibreOffice(); });
    layout->addWidget(cardOffice);
    info(layout, "内置图像与文件工具", "截图标注、常用图片转换、多图合并 PDF、文件整理与重复检查可直接使用。",
         "photo", {}, {});
    info(layout, Pipeline::hasTools() ? "Windows 工具  ·  已随包提供" : "Windows 工具  ·  文件缺失",
         "ZIP 压缩与解压使用本机 .NET Framework。文字识别需要 Windows 支持的 OCR 语言包。", "doc", {}, {});
    info(layout, Pipeline::hasPack() ? "PDF、图片与压缩包  ·  已提供" : "扩展组件  ·  可选",
         Pipeline::hasPack()
             ? "PDF 编辑与导出、试卷增强、AVIF 图片、7z 压缩和 RAR 解压。运行前会核对组件完整性。"
             : "请从项目发布页获取便携版，完整解压并保留 Components 目录。",
         "parts", {}, {});
    if (Pipeline::hasPack()) {
        auto *row = card("whiteCard");
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(16, 13, 16, 13);
        auto *labels = new QVBoxLayout;
        labels->addWidget(labelOf("音视频与 HEIC", "captionStrong"));
        auto *detail = labelOf("转码、提取音轨、视频截图和读取 HEIC 照片。", "hint");
        detail->setWordWrap(true);
        labels->addWidget(detail);
        h->addLayout(labels, 1);
        mediaButton = button(h, {}, {}, "accent", [this] { getMedia(); });
        layout->addWidget(row);
    }
    auto *hint = labelOf("所有功能永久免费。转换在本机完成，扩展工具仅在需要时启动。", "hint");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();
}
void Studio::refreshEngines() {
    if (!engineLabel)
        return;
    if (mediaButton) {
        const bool ready = Pipeline::hasMedia();
        mediaButton->setText(ready ? "已提供" : "下载组件");
        mediaButton->setEnabled(!ready);
    }
    const auto engine = Convert::officePath();
    QStringList apps;
    if (Convert::hasNativeOffice("test.docx"))
        apps << "Word";
    if (Convert::hasNativeOffice("test.xlsx"))
        apps << "Excel";
    if (Convert::hasNativeOffice("test.pptx"))
        apps << "PowerPoint";
    QString tip = apps.isEmpty() ? "未检测到受支持的 Microsoft Office。" : "本机可用  " + apps.join("  ·  ");
    tip += "\n";
    tip += engine.isEmpty() ? "需要本机安装相应 Office 应用，或选择 LibreOffice 的 soffice.exe / soffice.com。"
                            : "LibreOffice   " + QDir::toNativeSeparators(engine);
    engineLabel->setText(tip);
}
void Studio::getMedia() {
    if (host.busy || host.dragging || !Pipeline::hasPack() || Pipeline::hasMedia())
        return;
    QMessageBox question(QMessageBox::Question, "下载可选组件", "添加音视频与 HEIC 支持？",
                         QMessageBox::NoButton, &host);
    question.setInformativeText(
        "将从 www.gyan.dev 和 files.pythonhosted.org 下载 FFmpeg 9.1 与 pillow-heif 1.9.0。\n\n"
        "下载约 41 MiB，安装时请预留 200 MiB。核对文件后保存在程序旁的 ExtraComponents。"
        "不会上传你的文件，也不会更改系统设置。");
    auto *proceed = question.addButton("下载并校验", QMessageBox::AcceptRole);
    auto *cancel = question.addButton("取消", QMessageBox::RejectRole);
    question.setDefaultButton(cancel);
    question.exec();
    if (question.clickedButton() != proceed || host.busy || host.dragging)
        return;
    host.cancelTask = std::make_shared<std::atomic_bool>(false);
    host.start("正在下载并核对可选组件…", [this, flag = host.cancelTask, selection = host.ids()] {
        Pipeline::Control control{flag, [this](int done, int total) { host.reportProgress(0, 1, done, total); }};
        try {
            Pipeline::fetchMedia(control);
        } catch (const std::exception &error) {
            if (flag->load())
                return Window::Result{selection, {}, "已取消组件下载，原有文件保持不变。"};
            return Window::Result{selection, {QString::fromUtf8(error.what())}, "未能添加可选组件。"};
        }
        return Window::Result{selection, {}, "音视频与 HEIC 组件已就绪，可以直接使用。"};
    });
}
void Studio::verifyComponents() {
    if (!Pipeline::hasPack()) {
        host.feedback("未找到扩展组件，请完整解压便携版。", "attention");
        return;
    }
    host.start("正在核对组件清单与文件完整性…", [selection = host.ids()] {
        Pipeline::verifyPack();
        return Window::Result{selection, {}, "已通过扩展组件完整性检查。"};
    });
}
