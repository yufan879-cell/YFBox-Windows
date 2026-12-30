#include "cache_dialog.h"
#include "cache.h"
#include "visual.h"
#include <QtConcurrent/QtConcurrentRun>

namespace {
class CacheDialog final : public QDialog {
  public:
    explicit CacheDialog(QWidget *parent) : QDialog(parent) {
        setWindowTitle("C 盘缓存清理 · YF box");
        setMinimumWidth(452);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(24, 20, 24, 20);
        box->setSpacing(10);
        auto *header = new QHBoxLayout;
        auto *logo = new QLabel;
        logo->setPixmap(glyph("clean", "#3261DA").pixmap(26, 26));
        header->addWidget(logo);
        header->addWidget(labelOf("C 盘缓存清理", "brand"));
        header->addStretch();
        space = labelOf("", "hint");
        header->addWidget(space);
        box->addLayout(header);
        auto *explain = labelOf("仅检查当前用户的缓存。跳过使用中的浏览器、链接和受保护文件。", "hint");
        explain->setWordWrap(true);
        box->addWidget(explain);
        auto *panel = new QFrame;
        panel->setObjectName("cachePanel");
        auto *grid = new QGridLayout(panel);
        grid->setContentsMargins(16, 12, 16, 12);
        grid->setVerticalSpacing(5);
        for (int i = 0; i < 5; ++i) {
            auto *check = new QCheckBox("正在扫描…");
            check->setCursor(Qt::PointingHandCursor);
            auto *detail = labelOf("", "hint");
            auto *value = labelOf("", "captionStrong");
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            value->setMinimumWidth(value->fontMetrics().horizontalAdvance("1024 MiB"));
            auto *preview = actionButton("明细", {}, "link");
            check->setEnabled(false);
            preview->setEnabled(false);
            boxes.push_back(check);
            details.push_back(detail);
            sizes.push_back(value);
            links.push_back(preview);
            grid->addWidget(check, 2 * i, 0);
            grid->addWidget(detail, 2 * i + 1, 0);
            grid->addWidget(value, 2 * i, 1, 2, 1, Qt::AlignRight);
            grid->addWidget(preview, 2 * i, 2, 2, 1);
            connect(check, &QCheckBox::toggled, this, [this] { updateSelection(); });
            connect(preview, &QPushButton::clicked, this, [this, i] { showFiles(i); });
        }
        grid->setColumnStretch(0, 1);
        box->addWidget(panel);
        report = labelOf("正在扫描，尚未删除任何文件。", "captionStrong");
        report->setWordWrap(true);
        box->addWidget(report);
        auto *note = labelOf("仅移到回收站，回收站不可用时跳过。实际可用空间以 Windows 为准。"
                             "不清理微信、下载目录和文件站。",
                             "hint");
        note->setWordWrap(true);
        box->addWidget(note);
        auto *actions = new QHBoxLayout;
        rescan = actionButton("重新扫描", {}, "flat");
        closeButton = actionButton("取消");
        apply = actionButton("一键清理", {}, "primary");
        actions->addWidget(rescan);
        actions->addStretch();
        actions->addWidget(closeButton);
        actions->addWidget(apply);
        box->addLayout(actions);
        connect(rescan, &QPushButton::clicked, this, [this] { scan(); });
        connect(closeButton, &QPushButton::clicked, this, &CacheDialog::reject);
        connect(apply, &QPushButton::clicked, this, [this] { perform(); });
        connect(&scanner, &QFutureWatcher<Cache::Plan>::finished, this, [this] {
            plan = scanner.result();
            const auto &groups = plan.groups();
            for (int i = 0; i < groups.size(); ++i) {
                const auto &g = groups.at(i);
                boxes[i]->setText(g.name);
                boxes[i]->setChecked(g.count && g.suggested);
                sizes[i]->setText(g.count ? prettySize(g.bytes) : "—");
                details[i]->setText(g.unavailable.isEmpty() ? g.detail : g.unavailable);
                links[i]->setEnabled(g.count > 0);
                boxes[i]->setEnabled(g.count > 0);
            }
            setWorking(false);
            updateSelection();
            if (stop->load())
                QDialog::reject();
        });
        connect(&cleaner, &QFutureWatcher<Cache::Result>::finished, this, [this] {
            const auto r = cleaner.result();
            setWorking(false);
            report->setText(
                QString("%1已清理 %2 项（%3），跳过 %4 项。%5")
                    .arg(r.stopped ? "已停止。" : "")
                    .arg(r.removed)
                    .arg(prettySize(r.bytes))
                    .arg(r.skipped)
                    .arg(r.skipped ? "部分文件被占用、已变更或没有权限。" : "可重新扫描查看剩余缓存。"));
            updateSpace();
            apply->setEnabled(false);
            for (int i = 0; i < boxes.size(); ++i) {
                boxes[i]->setEnabled(false);
                links[i]->setEnabled(false);
                sizes[i]->setText("—");
                QSignalBlocker block(boxes[i]);
                boxes[i]->setChecked(false);
            }
            plan = Cache::Plan{};
        });
        resize(486, sizeHint().height());
        scan();
    }

    ~CacheDialog() override {
        if (stop)
            stop->store(true);
        scanner.waitForFinished();
        cleaner.waitForFinished();
    }

    void reject() override {
        if (working) {
            stop->store(true);
            closeButton->setEnabled(false);
            report->setText("正在停止，请稍候…");
        } else
            QDialog::reject();
    }

  private:
    void updateSpace() {
        const QStorageInfo drive("C:/");
        space->setText(drive.isReady() ? "可用 " + prettySize(drive.bytesAvailable()) : QString());
    }
    void setWorking(bool run) {
        working = run;
        closeButton->setText(run ? "停止" : "关闭");
        closeButton->setEnabled(true);
        rescan->setEnabled(!run);
        if (run) {
            apply->setEnabled(false);
            for (auto *box : boxes)
                box->setEnabled(false);
            for (auto *link : links)
                link->setEnabled(false);
        }
    }
    void scan() {
        if (working)
            return;
        setWorking(true);
        for (int i = 0; i < boxes.size(); ++i) {
            boxes[i]->setChecked(false);
            sizes[i]->setText("—");
            details[i]->clear();
            boxes[i]->setText("正在扫描…");
        }
        report->setText("正在扫描，尚未删除任何文件。");
        updateSpace();
        stop = std::make_shared<std::atomic_bool>(false);
        scanner.setFuture(QtConcurrent::run([token = stop] { return Cache::Plan::scan(token); }));
    }
    void updateSelection() {
        if (working || plan.groups().size() != boxes.size())
            return;
        chosen.clear();
        total = 0;
        bytes = 0;
        for (int i = 0; i < boxes.size(); ++i)
            if (boxes[i]->isChecked() && boxes[i]->isEnabled()) {
                chosen.insert(i);
                total += plan.groups().at(i).count;
                bytes += plan.groups().at(i).bytes;
            }
        apply->setEnabled(total > 0);
        const QString summary =
            total ? QString("已选 %1 项，共 %2").arg(total).arg(prettySize(bytes)) : "未选中可清理的缓存。";
        report->setText(plan.note().isEmpty() ? summary : plan.note() + " " + summary);
    }
    void showFiles(int index) {
        QDialog d(this);
        d.setWindowTitle(plan.groups().at(index).name + " · 扫描明细");
        auto *box = new QVBoxLayout(&d);
        box->addWidget(labelOf("相对于本地应用数据目录的路径，最多展示前 200 个文件。", "hint"));
        auto *view = new QPlainTextEdit;
        view->setReadOnly(true);
        view->setPlainText(plan.preview(index).join("\n"));
        box->addWidget(view);
        auto *done = actionButton("返回", {}, "accent");
        box->addWidget(done);
        connect(done, &QPushButton::clicked, &d, &QDialog::accept);
        d.resize(500, 345);
        d.exec();
    }
    void perform() {
        if (working || chosen.isEmpty())
            return;
        QStringList names;
        for (int i = 0; i < boxes.size(); ++i)
            if (chosen.contains(i))
                names << plan.groups().at(i).name;
        QMessageBox d(QMessageBox::Question, "确认清理 C 盘缓存", {}, QMessageBox::NoButton, this);
        d.setTextFormat(Qt::PlainText);
        d.setText(names.join("、") +
                  QString("\n\n将 %1 个文件移入回收站，合计 %2。仅处理勾选的缓存。文件在回收站内仍占用空间。")
                      .arg(total)
                      .arg(prettySize(bytes)));
        auto *yes = d.addButton("移入回收站", QMessageBox::AcceptRole);
        d.setDefaultButton(d.addButton("取消", QMessageBox::RejectRole));
        d.exec();
        if (d.clickedButton() != yes)
            return;
        setWorking(true);
        report->setText("正在复核并清理所选文件…");
        stop = std::make_shared<std::atomic_bool>(false);
        cleaner.setFuture(QtConcurrent::run(
            [snapshot = plan, selected = chosen, token = stop] { return snapshot.clean(selected, token); }));
    }
    QList<QCheckBox *> boxes;
    QList<QLabel *> details, sizes;
    QList<QPushButton *> links;
    QPushButton *rescan, *apply, *closeButton;
    QLabel *report, *space;
    QSet<int> chosen;
    qint64 bytes = 0;
    int total = 0;
    bool working = false;
    Cache::Stop stop;
    Cache::Plan plan;
    QFutureWatcher<Cache::Plan> scanner;
    QFutureWatcher<Cache::Result> cleaner;
};
} // namespace
void showCacheDialog(QWidget *parent) {
    CacheDialog dialog(parent);
    dialog.exec();
}
