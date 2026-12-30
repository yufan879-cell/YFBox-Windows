#include "pipeline.h"
#include "convert.h"
#include "inbox.h"
#include "shelf.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QPageSize>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSet>
#include <QStringConverter>
#include <QTextDocument>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <stdexcept>
#ifdef Q_OS_WIN
#include "winfiles.h"
#include "winoffice.h"
#endif

static void registerWorker() {
    Q_INIT_RESOURCE(worker);
}

namespace Pipeline {
namespace {
[[noreturn]] void fail(const QString &why) {
    throw std::runtime_error(why.toUtf8().constData());
}
QString componentDir() {
    return QCoreApplication::applicationDirPath() + "/Components";
}
void regular(const QString &path) {
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(QFileInfo(path).absolutePath()))
        fail("请使用本机普通文件。");
    const auto attr = GetFileAttributesW(WinFiles::wide(WinFiles::nativePath(path)));
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY |
                                                    FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_OFFLINE)))
        fail("文件不可用或属于链接。");
#endif
    QFileInfo f(path);
    if (!f.isFile() || !f.isAbsolute() || f.isSymLink() || !f.isReadable() || !Shelf::validName(f.fileName()))
        fail("普通文件检查失败，请核对文件路径和名称。");
}
QByteArray digest(const QString &path, const Control &control = {}) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        fail("无法读取待核验文件。");
    while (!in.atEnd()) {
        control.check();
        const auto bytes = in.read(1024 * 1024);
        if (bytes.isEmpty() && !in.atEnd())
            fail("读取待核验文件时出错。");
        hash.addData(bytes);
    }
    if (in.error() != QFile::NoError)
        fail("文件读取失败。");
    return hash.result().toHex();
}
QString subfolder(const QString &folder, const QString &name) {
    const auto path = QDir(folder).filePath(name);
    if (!QDir().mkdir(path))
        fail("无法创建独立的转换目录。");
    return path;
}
void save(const QString &path, const QByteArray &data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(data) != data.size() || !f.flush())
        fail("无法写入文件。请检查磁盘可用空间。");
}
QString newFile(const QString &folder, QString stem, const QString &suffix) {
    if (stem.isEmpty())
        stem = "YF box";
    QString ext = suffix.isEmpty() ? QString() : "." + suffix;
    if (!ext.isEmpty() && stem.endsWith(ext, Qt::CaseInsensitive))
        stem.chop(ext.size());
    if (!Shelf::validName(stem + ext) || stem.size() > 200)
        fail("文件名包含无效字符或过长。");
    QString name = stem + ext;
    for (int k = 2; QFileInfo::exists(QDir(folder).filePath(name)); ++k)
        name = stem + QString(" (%1)").arg(k) + ext;
    return QDir(folder).filePath(name);
}
QString moveResult(const QString &source, const QString &dest, QString stem = {}) {
    const QFileInfo f(source);
    const auto result = newFile(dest, stem.isEmpty() ? f.completeBaseName() : stem, f.suffix());
    if (!QFile::rename(source, result))
        fail("生成结果文件名时出错。");
    return result;
}
class OfflineDocument final : public QTextDocument {
  protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};
QString textFile(const QString &file, const QString &folder, bool toPdf, QString name) {
    QFile input(file);
    if (!input.open(QFile::ReadOnly) || input.size() > 4 * 1024 * 1024)
        fail("仅支持不超过 4 MiB 的文本。");
    const auto raw = input.readAll();
    QStringDecoder decoder(QStringConverter::encodingForData(raw).value_or(QStringConverter::Utf8));
    QString text = decoder(raw);
    if (decoder.hasError() || text.contains(QChar::Null))
        fail("请先将文档另存为 UTF-8。");
    const QString suffix = QFileInfo(file).suffix().toLower();
    OfflineDocument doc;
    doc.setDefaultFont(QFont("Microsoft YaHei UI", 11));
    doc.setDocumentMargin(28);
    if (suffix == "htm" || suffix == "html") {
        text.remove(QRegularExpression(R"(<(script|style|iframe)[^>]*>.*?</\1\s*>)",
                                       QRegularExpression::CaseInsensitiveOption |
                                           QRegularExpression::DotMatchesEverythingOption));
        text.remove(QRegularExpression("<(?:img|object|link|base|embed|svg)\\b[^>]*>",
                                       QRegularExpression::CaseInsensitiveOption));
        doc.setHtml(text);
    } else if (suffix == "md" || suffix == "markdown") {
        doc.setMarkdown(text, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) |
                                  QTextDocument::MarkdownNoHTML);
    } else {
        if (suffix == "csv")
            text.replace(',', QChar('\t'));
        doc.setPlainText(text);
    }
    const auto destination = newFile(folder, name, toPdf ? "pdf" : "txt");
    if (toPdf) {
        QPdfWriter writer(destination);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setResolution(144);
        writer.setCreator("YF box");
        doc.print(&writer);
    } else
        save(destination, doc.toPlainText().toUtf8());
    if (!QFileInfo::exists(destination) || QFileInfo(destination).size() < 1)
        fail("文本导出未生成有效文件。");
    if (toPdf && !doc.toPlainText().trimmed().isEmpty()) {
        QFile pdf(destination);
        if (!pdf.open(QFile::ReadOnly))
            fail("无法验证 PDF 输出。");
        bool hasFont = false;
        QByteArray carry;
        while (!pdf.atEnd()) {
            auto data = carry + pdf.read(65536);
            if (data.contains("/ToUnicode") || data.contains("/FontDescriptor")) {
                hasFont = true;
                break;
            }
            carry = data.right(20);
        }
        if (!hasFont)
            fail("当前环境没有可用的打印字体，已阻止生成空白 PDF。");
    }
    return destination;
}
QStringList officeDocs(const QStringList &inputs, const QString &work, const QJsonObject &opts,
                       const Control &control, bool passthrough) {
    const auto engine = opts.value("engine").toString("auto");
    QStringList result;
    for (int i = 0; i < inputs.size();) {
        control.check();
        const auto &input = inputs[i];
        if (!isOffice(input)) {
            if (!passthrough)
                fail("请选择办公文档。");
            result << input;
            ++i;
            continue;
        }
        const auto active = engine == "auto" ? Convert::preferredEngine(input) : engine;
        int batch = Convert::officeGroupSize(inputs, i, active);
        const auto dir = subfolder(work, "docs-" + QString::number(i));
        // Only helper-produced basenames determine the output, not user paths.
        QSet<QString> seen;
        for (int k = 0; k < batch; ++k) {
            const auto stem = QFileInfo(inputs[i + k]).completeBaseName().toCaseFolded();
            if (seen.contains(stem)) {
                batch = k;
                break;
            }
            seen.insert(stem);
        }
        auto converts = Convert::officeToPdfs(inputs.mid(i, batch), dir, active);
        for (auto &converted : converts) {
            if (!converted.error.isEmpty())
                fail(converted.error);
            result << converted.path;
        }
        i += batch;
        control.report(i, inputs.size());
    }
    return result;
}
QStringList duplicateReport(const QStringList &inputs, const QString &dir, const Control &control) {
    QMap<qint64, QStringList> sizes;
    for (const auto &input : inputs)
        sizes[QFileInfo(input).size()] << input;
    QMap<QByteArray, QStringList> byHash;
    int processed = 0;
    for (const auto &same : sizes) {
        if (same.size() > 1)
            for (const auto &file : same) {
                byHash[digest(file, control)] << file;
                control.report(++processed, inputs.size());
            }
    }
    QString body;
    int groups = 0;
    for (const auto &same : byHash) {
        if (same.size() < 2)
            continue;
        body += QString("\n第 %1 组，共 %2 份\n").arg(++groups).arg(same.size());
        for (const auto &file : same)
            body += "  " + QFileInfo(file).fileName() + "\n";
    }
    body.prepend(QString("已检查 %1 项，发现 %2 组相同内容。保留全部文件。\n").arg(inputs.size()).arg(groups));
    const auto report = newFile(dir, "重复文件检查", "txt");
    save(report, body.toUtf8());
    return {report};
}
} // namespace

void Control::check() const {
    if (stop && stop->load())
        fail("任务已取消，原件保持不变。");
}
void Control::report(int done, int total) const {
    if (progress)
        progress(done, total);
}
namespace {
constexpr auto standardManifest = "0b2cabacf4b7e1174eb990a2f56f65a23df8b595a806a096432229a4c0a5b7cf";
constexpr auto fullManifest = "dbe9e5fd2a90248a84dc8dd069de860ed5b2912d9aa1d6a10411a7cf5337e063";
constexpr auto extraManifest = "011a2d1c206df7db381aaecaa222c8a171d33fb40fdc9b77c29af228021866aa";

QString extrasDir() {
    return QCoreApplication::applicationDirPath() + "/ExtraComponents";
}
void ensureScripts() {
    static const bool registered = [] {
        registerWorker();
        return true;
    }();
    Q_UNUSED(registered);
}
void verifyTree(const QString &root, bool extra, const Control &control = {}) {
    const auto manifest = QDir(root).filePath("manifest.json");
    regular(manifest);
    QFile input(manifest);
    if (input.size() > 128 * 1024 || !input.open(QIODevice::ReadOnly))
        fail("无法读取扩展组件清单。");
    const auto bytes = input.read(128 * 1024 + 1);
    const auto hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    const auto expected = extra ? (hash == extraManifest ? 29 : 0)
                                : (hash == standardManifest ? 328 : hash == fullManifest ? 357 : 0);
    if (!expected)
        fail("扩展组件校验失败，请使用原版便携包。");
    const auto all = QJsonDocument::fromJson(bytes).object();
    if (all.size() != expected)
        fail("组件清单不完整。");
    // A fresh process checks all hashes. Reuse checks only for unchanged file identities in this run.
    static QMutex mutex;
    static QHash<QString, QString> cache;
    QMutexLocker lock(&mutex);
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const auto f = it.nextFileInfo();
        if (f.isJunction() || f.isSymLink())
            fail("扩展组件内不能出现目录链接。");
        const auto rel = QDir(root).relativeFilePath(f.absoluteFilePath());
        if (!f.isDir() && rel != "manifest.json" && !all.contains(rel))
            fail("扩展目录内存在额外文件，请使用干净的组件目录。");
    }
    for (auto entry = all.begin(); entry != all.end(); ++entry) {
        control.check();
        const auto path = QDir(root).filePath(entry.key());
        regular(path);
#ifdef Q_OS_WIN
        const auto info = Inbox::check(path);
        if (info.stamp.isEmpty())
            fail("组件被占用或不可用。");
        if (cache.value(path) == info.stamp)
            continue;
#endif
        if (digest(path, control) != entry.value().toString().toLatin1())
            fail("组件文件已变更，校验失败。请重新解压组件。");
#ifdef Q_OS_WIN
        cache.insert(path, info.stamp);
#endif
    }
}

void runHelper(const QString &executable, const QStringList &arguments, const QString &work, int timeout,
               const Control &control) {
#ifdef Q_OS_WIN
    try {
        WinOffice::run(executable, arguments, work, timeout, [&] {
            if (control.stop && control.stop->load())
                return false;
            QFile report(QDir(work).filePath("progress"));
            if (report.open(QIODevice::ReadOnly)) {
                const auto parts = report.read(50).split('/');
                if (parts.size() == 2 && parts.last().toInt() > 0)
                    control.report(parts.first().toInt(), parts.last().toInt());
            }
            return true;
        });
    } catch (const std::exception &) {
        control.check();
        QFile err(QDir(work).filePath("error.txt"));
        if (err.open(QIODevice::ReadOnly)) {
            const auto message = QString::fromUtf8(err.read(1500)).trimmed();
            if (!message.isEmpty())
                fail(message);
        }
        throw;
    }
    control.check();
#else
    fail("此操作需要 Windows x64。");
#endif
}
} // namespace

void verifyPack() {
    verifyTree(componentDir(), false);
    if (QFileInfo::exists(extrasDir()))
        verifyTree(extrasDir(), true);
}

void fetchMedia(const Control &control) {
    control.check();
    verifyTree(componentDir(), false, control);
    if (hasMedia() || QFileInfo::exists(extrasDir()))
        fail("已存在可选组件目录。请先在「组件」页校验已有文件。");
    const auto home = QCoreApplication::applicationDirPath();
    QTemporaryDir job(home + "/yfbox-extra-XXXXXX");
    if (!job.isValid())
        fail("无法在程序旁写入文件，请把便携版解压到本机可写的文件夹。");
    ensureScripts();
    const auto script = job.filePath("fetch_extras.py");
    if (!QFile::copy(":/engine/fetch_extras.py", script))
        fail("无法创建可选组件下载任务。");
    const auto executable = componentDir() + "/Runtime/python.exe";
    regular(executable);
    control.check();
    runHelper(executable, {"-I", "-B", "-X", "utf8", script}, job.path(), 600000, control);
    const auto ready = job.filePath("ExtraComponents");
    verifyTree(ready, true, control);
    control.check();
    // Publish only an independently verified, complete directory. No existing files are replaced.
    if (!QDir().rename(ready, extrasDir()))
        fail("无法保存组件，已有文件未被覆盖。请检查程序目录。");
}

namespace {
QStringList execute(const QString &key, const QStringList &inputs, QJsonObject options, const QString &work,
                    const QString &out, const Control &control, bool native = false) {
#ifdef Q_OS_WIN
    QString executable;
    QStringList arguments;
    if (native) {
        executable = QCoreApplication::applicationDirPath() + "/YFBoxTools.exe";
        arguments << "--" + key;
    } else {
        verifyTree(componentDir(), false, control);
        executable = componentDir() + "/Runtime/python.exe";
        ensureScripts();
        const auto program = QDir(work).filePath("worker.py");
        if (!QFile::copy(":/engine/worker.py", program))
            fail("无法创建离线处理脚本。");
        QFile::setPermissions(program, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        arguments << "-I" << "-B" << "-X" << "utf8" << program;
        if (requiresMedia(key, inputs) && !QFileInfo::exists(componentDir() + "/Media/ffmpeg.exe")) {
            verifyTree(extrasDir(), true, control);
            arguments << "--extra-components";
        }
    }
    regular(executable);
    options.insert("op", key);
    options.insert("inputs", QJsonArray::fromStringList(inputs));
    options.remove("engine");
    const auto manifest = QJsonDocument(options).toJson(QJsonDocument::Compact);
    if (manifest.size() > 2 * 1024 * 1024)
        fail("请求过大，请分批处理。");
    save(QDir(work).filePath("request.json"), manifest);
    control.check();
    const bool media = key.startsWith("video-") || key.startsWith("audio-");
    runHelper(executable, arguments, work, media ? 1800000 : 600000, control);
    QStringList outputs;
    const auto entries = QDir(out).entryInfoList(
        QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
    if (entries.isEmpty() || entries.size() > 500)
        fail("未生成可用结果，或输出超过 500 个文件。");
    for (const auto &entry : entries) {
        const auto p = entry.absoluteFilePath();
        if (!entry.isFile() || entry.isHidden() || entry.isSymLink() || entry.isJunction() ||
            entry.canonicalPath() != QFileInfo(out).canonicalFilePath())
            fail("输出位置异常，未接收结果。");
        regular(p);
        if (key == "unzip" || key == "extract7")
            WinFiles::markDownloaded(p);
        outputs << p;
    }
    return outputs;
#else
    fail("此转换需要 Windows x64。");
#endif
}
} // namespace
QStringList run(const QString &key, const QStringList &inputs, const QJsonObject &options,
                const QString &workspace, const Control &control) {
    control.check();
    const auto reason = issue(key, inputs);
    if (!reason.isEmpty())
        fail(reason);
    if (inputs.isEmpty() || inputs.size() > 500)
        fail("请选择 1 到 500 个文件。");
    const auto dir = QDir(workspace);
    if (!dir.isAbsolute() || !dir.exists() ||
        !dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
        fail("处理目录不为空，已停止。");
#ifdef Q_OS_WIN
    if (!WinFiles::ordinaryFolder(workspace))
        fail("需要本地独立处理目录。");
#endif
    const auto out = subfolder(workspace, "out");
    auto name = options.value("name").toString().trimmed();
    if (!name.isEmpty() && (!Shelf::validName(name) || name.size() > 160))
        fail("请输入有效的输出文件名。");
    for (const auto &p : inputs)
        regular(p);
    if (key == "duplicates")
        return duplicateReport(inputs, out, control);
    if (key == "pdf" && !requiresPack(key, inputs))
        return {Convert::imagesToPdf(inputs, out, name)};
    if (key == "office" || (key == "merge" && usesOffice(key, inputs))) {
        const auto files = officeDocs(inputs, workspace, options, control, key == "merge");
        if (key == "merge")
            return execute("merge", files, options, workspace, out, control);
        QStringList docs;
        for (const auto &p : files)
            docs << moveResult(p, out,
                               name.isEmpty()
                                   ? QString()
                                   : name + (files.size() == 1
                                                 ? QString()
                                                 : QString(" %1").arg(docs.size() + 1, 2, 10, QChar('0'))));
        return docs;
    }
    if ((key.startsWith("image-") && !requiresPack(key, inputs)) || key == "text" || key == "plain" ||
        key == "rename") {
        QStringList products;
        const auto n = inputs.size();
        for (int i = 0; i < n; ++i) {
            control.check();
            const auto &source = inputs[i];
            const auto info = QFileInfo(source);
            const int first = qBound(1, options.value("start").toInt(1), 999999);
            const auto number = QString("%1").arg(i + first, 3, 10, QChar('0'));
            auto stem = name.isEmpty() ? info.completeBaseName() : name + (n == 1 ? QString() : " " + number);
            if (key == "rename") {
                const auto dest =
                    newFile(out, (name.isEmpty() ? QString("文件") : name) + " " + number, info.suffix());
                if (!QFile::copy(source, dest))
                    fail("无法生成命名副本。");
                products << dest;
            } else if (key == "text" || key == "plain") {
                products << textFile(source, out, key == "text", stem);
            } else {
                const auto tmp = subfolder(workspace, "img-" + QString::number(i));
                const auto dest =
                    Convert::reencode(source, tmp, key.mid(6), options.value("quality").toInt(90),
                                      options.value("edge").toInt(0), options.value("rotate").toInt(0));
                if (options.value("dated").toBool())
                    stem = info.lastModified().toString("yyyyMMdd") + "-" + number;
                products << moveResult(dest, out, stem);
            }
            control.report(i + 1, n);
        }
        return products;
    }
    if (key == "zip" || key == "organize" || key == "unzip" || key == "ocr") {
        auto req = options;
        if (key == "organize") {
            QJsonArray groups;
            for (const auto &p : inputs)
                groups.append(Inbox::category(p));
            req.insert("groups", groups);
        }
        return execute(key == "organize" ? "zip" : key, inputs, req, workspace, out, control, true);
    }
    return execute(key == "pdf" ? "merge" : key, inputs, options, workspace, out, control);
}
} // namespace Pipeline
