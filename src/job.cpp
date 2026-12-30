#include "window.h"
#include "studio.h"
#include "edge.h"
#include "convert.h"
#include "pipeline.h"
#include "transfer.h"
#include "winfiles.h"
#include <algorithm>

QStringList Window::selectedPaths() const {
    QStringList files;
    for (int i = 0; i < rows.size() && i < list->count(); ++i)
        if (list->item(i)->isSelected())
            files << rows[i].path;
    return files;
}
void Window::applyJob(const QString &key, const QJsonObject &opts, const QStringList &inputIds,
                      const Pipeline::Flow &flow) {
    if (busy || dragging || inputIds.isEmpty())
        return;
    QStringList files, documents;
    try {
        files = store.paths(inputIds);
    } catch (const std::exception &e) {
        warn(QString::fromUtf8(e.what()));
        return;
    }
    QJsonObject options = opts;
    bool needsOffice = Pipeline::usesOffice(key, files);
    for (const auto &s : flow.steps) {
        const auto obj = s.toObject();
        if (!obj.value("enabled").toBool(true))
            continue;
        const auto op = obj.value("op").toString();
        if (Pipeline::usesOffice(op, files) || op == "reports")
            needsOffice = true;
    }
    if (needsOffice) {
        for (const auto &f : files)
            if (Convert::isOffice(f) &&
                (flow.key != "lab" ||
                 QStringList{"doc", "docx", "odt", "rtf", "wps"}.contains(QFileInfo(f).suffix().toLower())))
                documents << f;
        if (!documents.isEmpty()) {
            const auto choice = chooseEngine(documents);
            if (choice.isEmpty())
                return;
            options.insert("engine", choice);
        }
    }
    cancelTask = std::make_shared<std::atomic_bool>(false);
    processing = true;
    const auto title = key.isEmpty() ? flow.name : Pipeline::label(key);
    start("正在处理  ·  " + title, [this, key, options, inputIds, flow, flag = cancelTask] {
        Result result;
        try {
            auto paths = store.paths(inputIds);
            const auto held = Transfer::hold(paths);
            const auto root =
                QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("Jobs");
            if (!QDir().mkpath(root)
#ifdef Q_OS_WIN
                || !WinFiles::ordinaryFolder(root)
#endif
            )
                throw std::runtime_error("无法创建本机转换工作目录。");
            QTemporaryDir job(QDir(root).filePath("yfbox-job-XXXXXX"));
            if (!job.isValid())
                throw std::runtime_error("无法创建本次任务的独立目录。");
            QFile marker(job.filePath(".yfbox-job"));
            const QByteArray tag = "YFBox offline transient job v1\n";
            if (!marker.open(QIODevice::WriteOnly | QIODevice::NewOnly) || marker.write(tag) != tag.size() ||
                !marker.flush() || !QDir(job.path()).mkdir("content"))
                throw std::runtime_error("创建任务标记失败。");
            marker.close();
            const auto workspace = job.filePath("content");
            Pipeline::Control control{flag, [this](int n, int total) {
                                          if (total > 0)
                                              reportProgress(qMax(0, n - 1), total, n > 0 ? 1 : 0, 1);
                                      }};
            auto products = key.isEmpty() ? Pipeline::runFlow(flow, paths, workspace,
                                                              options.value("engine").toString(), control)
                                          : Pipeline::run(key, paths, options, workspace, control);
            control.check();
            store.paths(inputIds);
            const auto batch = QUuid::createUuid().toString(QUuid::WithoutBraces);
            for (const auto &file : products) {
                const auto product = QFileInfo(file);
                if (!product.isFile() ||
                    !product.canonicalFilePath().startsWith(QFileInfo(workspace).canonicalFilePath() + "/",
                                                            Qt::CaseInsensitive))
                    throw std::runtime_error("结果路径无效，已停止接收。");
                result.selected << store.addFile(file, batch, "result").id;
            }
            result.message =
                QString("已生成 %1 份结果，原件保留。可拖出、复制或另存。").arg(result.selected.size());
            if (key == "pdf-small" || key == "video-small" || key == "pdf-optimize") {
                qint64 before = 0, after = 0;
                for (const auto &f : paths)
                    before += QFileInfo(f).size();
                for (const auto &f : products)
                    after += QFileInfo(f).size();
                result.message =
                    QString("处理前 %1  →  处理后 %2。").arg(prettySize(before), prettySize(after)) +
                    (after >= before ? "新文件没有变小，建议保留原件。" : "请核对画质后再使用。");
            }
        } catch (const std::exception &e) {
            const auto detail = QString::fromUtf8(e.what());
            if (flag->load()) {
                result.message = "本次处理已取消，原件保持不变。";
                result.selected.clear();
            } else {
                result.errors << detail;
                result.message =
                    result.selected.isEmpty()
                        ? "任务未完成，原件保持不变。"
                        : QString("已保留 %1 份完整结果。其余文件未完成。").arg(result.selected.size());
                result.selected.clear();
            }
        }
        return result;
    });
}
void Window::launchFlow(const Pipeline::Flow &flow) {
    applyJob({}, {}, ids(), flow);
}
void Window::expireCopies() {
    if (!retentionHours || expiryPaused || busy || dragging || QApplication::activeModalWidget() ||
        QApplication::activePopupWidget() || !waiting.isEmpty() || isVisible())
        return;
    if (edge && edge->isVisible() && edge->isExpanded())
        return;
    auto expired = store.expired(QDateTime::currentMSecsSinceEpoch(), retentionHours);
    const auto selected = ids();
    expired.removeIf([&](const auto &id) { return selected.contains(id); });
    if (expired.isEmpty())
        return;
    expired = expired.mid(0, 32);
    const auto hours = retentionHours;
    start("正在处理到期的临时副本…", [this, expired, selected, hours] {
        Result result;
        int count = 0;
        int skipped = 0;
        const auto eligible = store.expired(QDateTime::currentMSecsSinceEpoch(), hours);
        for (const auto &id : expired) {
            if (!eligible.contains(id))
                continue;
            try {
                if (store.state(id) != Shelf::State::Available) {
                    ++skipped;
                    continue;
                }
                store.trash(id);
                ++count;
            } catch (...) {
                ++skipped;
                break;
            }
        }
        result.selected = selected;
        result.message = QString("已将 %1 份到期副本移入回收站，跳过 %2 项。").arg(count).arg(skipped);
        return result;
    });
}
