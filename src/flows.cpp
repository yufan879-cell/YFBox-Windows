#include "pipeline.h"
#include "shelf.h"
#include "inbox.h"
#include "convert.h"
#include <QCollator>
#include <QDate>
#include <QDir>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QUuid>
#include <QRegularExpression>
#include <algorithm>

namespace Pipeline {
namespace {
[[noreturn]] void reject(const QString &message) {
    throw std::runtime_error(message.toUtf8().constData());
}
QJsonObject node(QString id, QJsonObject opts = {}) {
    opts.insert("op", id);
    return opts;
}
const QMap<QString, QString> internal{{"natural", "按文件名自然排序"},
                                      {"reports", "保留原件并将 Word 报告转 PDF"},
                                      {"group-check", "比较重复内容并保留全部文件"},
                                      {"wechat-check", "核对微信附件"}};
QString actionName(const QString &op) {
    return internal.contains(op) ? internal.value(op) : label(op);
}
QString expand(QString name) {
    return name.replace("{当前日期}", QDate::currentDate().toString("yyyyMMdd"));
}
QJsonObject validateStep(QJsonObject step) {
    const auto op = step.value("op").toString();
    if (actionName(op).isEmpty())
        reject("工作流中含不支持的操作。");
    const QStringList booleans{"deskew", "trim", "white", "dated", "number", "horizontal", "enabled"};
    static const QMap<QString, QPair<int, int>> ranges{
        {"quality", {10, 100}}, {"edge", {0, 7680}},    {"crf", {16, 38}},
        {"seconds", {1, 30}},   {"offset", {0, 86400}}, {"bitrate", {64, 320}},
        {"start", {1, 999999}}, {"dpi", {72, 300}},     {"rotate", {0, 270}}};
    for (auto it = step.constBegin(); it != step.constEnd(); ++it) {
        auto key = it.key();
        if (key == "op")
            continue;
        if (booleans.contains(key)) {
            if (!it.value().isBool())
                reject("工作流开关参数无效。");
        } else if (ranges.contains(key)) {
            const auto bounds = ranges.value(key);
            const auto n = it.value().toInt(-1);
            if (n < bounds.first || n > bounds.second || (key == "rotate" && n % 90))
                reject("工作流数值参数超出范围。");
        } else if (key == "name") {
            const auto v = it.value().toString();
            if (!it.value().isString() || (!v.isEmpty() && (!Shelf::validName(expand(v)) || v.size() > 128)))
                reject("工作流只接受文件名，不能包含路径。");
        } else if (key == "pages") {
            const auto s = it.value().toString();
            if (!it.value().isString() || s.size() > 512 || s.contains(QRegularExpression("[^0-9 ,，-]")))
                reject("工作流页码格式不正确。");
        } else
            reject("工作流含未知设置。仅接受内置动作，不导入程序、路径或命令。");
    }
    return step;
}
QStringList ordered(QStringList files) {
    QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(files.begin(), files.end(), [&](const auto &a, const auto &b) {
        return collator.compare(QFileInfo(a).fileName(), QFileInfo(b).fileName()) < 0;
    });
    return files;
}
} // namespace
QList<Flow> presets() {
    return {{"exam",
             "家教试卷整理",
             "按页名排序，纠偏、修白边，生成带页码的 A4 试卷。",
             {node("natural"), node("exam", {{"name", "试卷_{当前日期}"},
                                             {"deskew", true},
                                             {"trim", true},
                                             {"white", false},
                                             {"number", true}})},
             true},
            {"course",
             "微格教案及课程作业提交",
             "办公文档逐份转 PDF，再编号打包。可改为合并。",
             {node("office"), node("zip", {{"number", true}, {"name", "课程作业_{当前日期}"}})},
             true},
            {"lab",
             "物理实验报告整理",
             "保留实验数据和原报告，另转 Word 报告为 PDF，分类打包。",
             {node("reports"), node("organize", {{"number", true}, {"name", "物理实验_{当前日期}"}})},
             true},
            {"video",
             "视频压缩与分享",
             "长边 1280，转为 MP4。返回文件站后自行核对发送。",
             {node("video-small", {{"edge", 1280}, {"crf", 25}})},
             true},
            {"photos",
             "照片格式统一",
             "统一为 JPG，长边最多 2560，按修改日期和序号命名。",
             {node("image-jpg", {{"edge", 2560}, {"quality", 90}, {"dated", true}})},
             true},
            {"shots",
             "临时截图快速转发",
             "统一为 PNG，按序命名，处理完成后可拖出或复制图片。",
             {node("image-png", {{"name", "截图_{当前日期}"}})},
             true},
            {"archive",
             "多文件快速打包",
             "比对重复内容并附清单，按类型分组，全部保留。",
             {node("group-check"), node("organize", {{"name", "文件合辑_{当前日期}"}})},
             true},
            {"study",
             "PDF 学习资料整理",
             "按选定顺序合并 PDF、图片和办公文档，添加连续页码。",
             {node("merge", {{"name", "学习资料_{当前日期}"}, {"number", true}})},
             true},
            {"wechat",
             "微信资料一键整理",
             "先确认附件已落盘，按文件名排序、分类并生成 ZIP。",
             {node("wechat-check"), node("natural"),
              node("organize", {{"name", "微信资料_{当前日期}"}, {"number", true}})},
             true}};
}
Flow parseFlow(const QByteArray &data) {
    if (data.isEmpty() || data.size() > 65536)
        reject("工作流文件为空或超过 64 KiB。");
    QJsonParseError e;
    const auto obj = QJsonDocument::fromJson(data, &e).object();
    if (e.error != QJsonParseError::NoError || obj.value("version").toInt() != 1)
        reject("工作流版本或格式无效。");
    for (const auto &k : obj.keys())
        if (!QStringList{"version", "name", "detail", "steps"}.contains(k))
            reject("未知工作流字段。");
    Flow flow;
    flow.key = QUuid::createUuid().toString(QUuid::WithoutBraces);
    flow.name = obj.value("name").toString().trimmed();
    flow.detail = obj.value("detail").toString().trimmed();
    if (flow.name.size() > 38 || !Shelf::validName(flow.name) || flow.detail.size() > 160)
        reject("工作流名称或说明不符合要求。");
    const auto steps = obj.value("steps").toArray();
    if (steps.isEmpty() || steps.size() > 10)
        reject("工作流需要 1 到 10 个步骤。");
    bool creates = false;
    for (const auto &step : steps) {
        const auto value = validateStep(step.toObject());
        if (value.value("enabled").toBool(true) && !internal.contains(value.value("op").toString()))
            creates = true;
        flow.steps.append(value);
    }
    if (!creates)
        reject("请至少启用一个生成新文件的处理步骤。");
    return flow;
}
QByteArray serialize(const Flow &flow) {
    return QJsonDocument(
               QJsonObject{{"version", 1}, {"name", flow.name}, {"detail", flow.detail}, {"steps", flow.steps}})
        .toJson(QJsonDocument::Indented);
}
QString preview(const Flow &flow, const QStringList &files) {
    parseFlow(serialize(flow));
    QStringList lines;
    for (const auto &op : flow.steps) {
        auto step = op.toObject();
        if (!step.value("enabled").toBool(true))
            continue;
        auto label = actionName(step.value("op").toString());
        if (!step.value("name").toString().isEmpty())
            label += "  ·  " + expand(step.value("name").toString());
        lines << QString("%1.  %2").arg(lines.size() + 1).arg(label);
    }
    auto names = files.mid(0, 6);
    for (auto &f : names)
        f = QFileInfo(f).fileName();
    if (files.size() > 6)
        names << QString("另有 %1 项").arg(files.size() - 6);
    return QString("选中 %1 项，按以下步骤处理\n\n").arg(files.size()) + lines.join("\n") +
           (names.isEmpty() ? QString() : "\n\n" + names.join("\n")) +
           "\n\n只生成新文件。不会覆盖原件，也不会自动发送。";
}
QStringList runFlow(const Flow &flow, const QStringList &inputs, const QString &work,
                    const QString &officeEngine, const Control &control) {
    parseFlow(serialize(flow));
    if (inputs.isEmpty())
        reject("请先选择要处理的文件。");
    auto current = inputs;
    int i = 0;
    for (const auto &value : flow.steps) {
        auto opts = value.toObject();
        if (!opts.value("enabled").toBool(true))
            continue;
        const auto op = opts.take("op").toString();
        if (!officeEngine.isEmpty())
            opts.insert("engine", officeEngine);
        if (opts.contains("name"))
            opts.insert("name", expand(opts.value("name").toString()));
        const auto dir = QDir(work).filePath("step-" + QString::number(++i));
        control.check();
        if (!QDir().mkdir(dir))
            reject("无法创建工作流临时目录。");
        if (op == "natural")
            current = ordered(current);
        else if (op == "reports") {
            QStringList docs;
            for (const auto &p : current)
                if (QStringList{"docx", "doc", "odt", "rtf", "wps"}.contains(QFileInfo(p).suffix().toLower()))
                    docs << p;
            if (docs.isEmpty())
                reject("未选中可转为 PDF 的 Word 或文字报告。");
            current += run("office", docs, opts, dir, control);
        } else if (op == "group-check") {
            current += run("duplicates", current, opts, dir, control);
        } else if (op == "wechat-check") {
            for (const auto &file : current)
                if (!Inbox::check(file, true).complete)
                    reject("部分附件尚未完整下载，请先核对。");
        } else
            current = run(op, current, opts, dir, control);
        control.report(i, flow.steps.size());
    }
    // A flow may use an original as an input to later steps, never return it as a disposable result.
    for (const auto &f : current)
        if (!QFileInfo(f).absoluteFilePath().startsWith(QDir::cleanPath(work) + "/", Qt::CaseInsensitive))
            reject("工作流末尾应当是生成文件的步骤。");
    return current;
}
} // namespace Pipeline
