#include "convert.h"

#include <QCoreApplication>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include "winoffice.h"
#include "winfiles.h"
#endif
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUrl>
#include <stdexcept>

namespace {
[[noreturn]] void fail(const QString &s) {
    throw std::runtime_error(s.toUtf8().constData());
}
QString destination(const QString &dir, const QString &name) {
    const QFileInfo d(dir);
    if (!d.isDir() || d.isSymLink())
        fail("输出目录不可用");
    const QString path = QDir(d.absoluteFilePath()).filePath(name);
    if (QFileInfo::exists(path))
        fail("目标文件已存在，请更换输出目录");
    return path;
}
void requireFile(const QString &file) {
    const QFileInfo info(file);
    if (!info.isFile() || !info.isReadable() || info.isSymLink())
        fail("无法读取普通文件：" + info.fileName());
}
QImage load(const QString &file, QSize outputBounds = {}, bool forClipboard = false) {
    requireFile(file);
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const auto supported = [](QSize s) {
        return s.isValid() && !s.isEmpty() && s.width() <= 32000 && s.height() <= 32000 &&
               qint64(s.width()) * s.height() <= 48000000;
    };
    const QString name = QFileInfo(file).fileName();
    if (!Convert::isImage(file) || !reader.canRead())
        fail("无法识别图片：" + name);
    const QByteArray format = reader.format().toLower();
    if (!Convert::allowedImageFormat(format))
        fail("图片格式不支持，或缺少对应的解码器。" + name);
    const QSize size = reader.size();
    if (!supported(size))
        fail("图片尺寸无效或超过 4800 万像素或单边 32000 像素：" + name);
    if (forClipboard && qint64(size.width()) * size.height() > 24000000)
        fail("图片超过 2400 万像素，请使用“复制文件”以减少剪贴板内存占用。");
    // Bound the raster passed to the PDF writer by the printable area at
    // 200 dpi. JPEG can also downsample in its decoder. Re-encoding stays 1:1.
    if (outputBounds.isValid()) {
        if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
            outputBounds.transpose();
        if (size.width() > outputBounds.width() || size.height() > outputBounds.height()) {
            const auto scaled = size.scaled(outputBounds, Qt::KeepAspectRatio);
            reader.setScaledSize(scaled.expandedTo(QSize(1, 1)));
        }
    }
    QImage img = reader.read();
    if (img.isNull() || !supported(img.size()))
        fail("图片解码失败，请检查文件及可用内存：" + name);
    img.setDevicePixelRatio(1);
    return img;
}
void start(QTemporaryFile &temp) {
    if (!temp.open())
        fail("无法创建转换临时文件，请检查权限和剩余空间");
}
void checkPdf(QFile &pdf) {
    if (pdf.size() < 32 || !pdf.seek(0) || pdf.read(5) != "%PDF-" ||
        !pdf.seek(qMax<qint64>(0, pdf.size() - 2048)) || !pdf.readAll().trimmed().endsWith("%%EOF"))
        fail("PDF 结构检查未通过，请核对源文件或转换引擎");
}
QString commit(QTemporaryFile &temp, const QString &dest, bool pdf) {
    if (!temp.flush() || temp.size() == 0 || temp.error() != QFileDevice::NoError)
        fail("写入转换结果失败，请检查剩余空间");
    if (pdf)
        checkPdf(temp);
    temp.close();
    if (!temp.rename(dest))
        fail("无法保存结果，请检查目标名称和写入权限");
    temp.setAutoRemove(false);
    return dest;
}
QStringList installed() {
    QStringList choices;
#ifdef Q_OS_WIN
    QSettings registry(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion"),
                       QSettings::NativeFormat);
    for (const auto &name : {"soffice.com", "soffice.exe"})
        choices.append(QDir(QCoreApplication::applicationDirPath())
                           .filePath(QStringLiteral("Tools/LibreOffice/program/") + name));
    QStringList roots;
    for (const auto &key : {"ProgramW6432Dir", "ProgramFilesDir", "ProgramFilesDir (x86)"}) {
        const QString root = QDir::fromNativeSeparators(registry.value(key).toString());
        if (root.size() > 3 && root.mid(1, 2) == ":/")
            roots.append(root);
    }
    roots.removeDuplicates();
    for (const auto &exe : {"soffice.com", "soffice.exe"})
        for (const QString &root : roots)
            choices.append(QDir(root).filePath(QStringLiteral("LibreOffice/program/") + exe));
#elif defined(Q_OS_MACOS)
    choices << "/Applications/LibreOffice.app/Contents/MacOS/soffice";
#else
    choices << "/usr/bin/soffice" << "/usr/bin/libreoffice";
#endif
    QStringList found;
    for (const auto &s : choices) {
        const QFileInfo f(s);
        if (f.isFile() && f.isExecutable())
            found.append(f.absoluteFilePath());
    }
    return found;
}
} // namespace

namespace Convert {
static QString engineSettings() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("engines.ini");
}
QString officePath() {
#ifdef Q_OS_WIN
    const QSettings preferences(engineSettings(), QSettings::IniFormat);
    const auto path = QDir::fromNativeSeparators(preferences.value("LibreOffice/program").toString());
    if (WinFiles::localDrive(path) && WinFiles::ordinaryFolder(QFileInfo(path).absolutePath()) &&
        QFileInfo(path).isFile())
        return path;
#endif
    return installed().value(0);
}
bool saveOfficePath(const QString &engine) {
    if (!engine.isEmpty() && !trustedOfficePath(engine))
        return false;
    QSettings preferences(engineSettings(), QSettings::IniFormat);
    if (engine.isEmpty())
        preferences.remove("LibreOffice/program");
    else
        preferences.setValue("LibreOffice/program", QDir::fromNativeSeparators(engine));
    preferences.sync();
    return preferences.status() == QSettings::NoError;
}
QString preferredEngine(const QString &file) {
    return hasNativeOffice(file) ? nativeOffice() : officePath();
}
QString nativeOffice() {
    return "Microsoft Office";
}
bool hasNativeOffice(const QString &file) {
#ifdef Q_OS_WIN
    return WinOffice::supports(file);
#else
    Q_UNUSED(file);
    return false;
#endif
}
bool trustedOfficePath(const QString &engine) {
    if (engine.isEmpty())
        return false;
#ifdef Q_OS_WIN
    return WinOffice::trustedLibreOffice(engine);
#else
    return installed().contains(engine);
#endif
}

QImage clipboardImage(const QString &file) {
    return load(file, {}, true);
}
bool isImage(const QString &path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (!allowedImageFormat(ext.toLatin1()))
        return false;
    static const auto formats = QImageReader::supportedImageFormats();
    return formats.contains(ext.toLatin1()) || (ext == "jpg" && formats.contains("jpeg")) ||
           (ext == "tif" && formats.contains("tiff"));
}
bool allowedImageFormat(QByteArray format) {
    const static QList<QByteArray> allowed{"png", "jpeg", "jpg", "bmp", "gif", "webp", "tiff", "tif"};
    return allowed.contains(format.toLower());
}
bool isOffice(const QString &path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    static const QStringList supported{"docx", "xlsx", "pptx", "doc", "xls", "ppt", "odt",
                                       "ods",  "odp",  "rtf",  "wps", "et",  "dps"};
    return supported.contains(ext);
}
QString imagesToPdf(const QStringList &files, const QString &outputDir, QString name) {
    if (files.isEmpty())
        fail("请至少选择一张图片");
    name = name.trimmed();
    if (name.isEmpty())
        name = "图片合并";
    if (name.endsWith(".pdf", Qt::CaseInsensitive))
        name.chop(4);
    static const QRegularExpression invalid(
        R"rx([\\/<>:"|?*\x00-\x1f\x{202a}-\x{202e}\x{2066}-\x{2069}]|^(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9¹²³]|LPT[1-9¹²³]) *(?:\.|$))rx",
        QRegularExpression::CaseInsensitiveOption);
    if (name.isEmpty() || name.size() > 120 || name.endsWith('.') || name.endsWith(' ') ||
        invalid.match(name).hasMatch())
        fail("请输入 1 至 120 字的文件名，不要包含路径或特殊符号。");
    const QString dest = destination(outputDir, name + ".pdf");
    QTemporaryFile temp(dest + ".XXXXXX");
    start(temp);
    {
        QPdfWriter pdf(&temp);
        pdf.setCreator("YF box for Windows");
        pdf.setResolution(200);
        if (!pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Portrait,
                                           QMarginsF(8, 8, 8, 8), QPageLayout::Millimeter)))
            fail("无法设置 A4 页面");
        QPainter p;
        if (!p.begin(&pdf))
            fail("无法开始写入 PDF");
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        bool first = true;
        for (const auto &file : files) {
            QImage img = load(file, QSize(pdf.width(), pdf.height()));
            if (!first && !pdf.newPage())
                fail("无法添加 PDF 页面");
            first = false;
            const QRect bounds(0, 0, pdf.width(), pdf.height());
            QRect target(QPoint(0, 0),
                         img.size().scaled(bounds.size(), Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
            target.moveCenter(bounds.center());
            p.drawImage(target, img);
        }
        if (!p.end())
            fail("PDF 写入失败");
    }
    return commit(temp, dest, true);
}
QString reencode(const QString &file, const QString &outputDir, const QString &format, int quality, int edge,
                 int rotate) {
    if (!QStringList{"png", "jpg", "bmp", "webp", "tiff"}.contains(format) || quality < 10 || quality > 100 ||
        edge < 0 || edge > 12000 || rotate < 0 || rotate > 270 || rotate % 90)
        fail("不支持的图片输出格式或参数。");
    const QString dest = destination(outputDir, QFileInfo(file).completeBaseName() + "." + format);
    QImage img = load(file, edge > 0 ? QSize(edge, edge) : QSize());
    if (edge > 0 && qMax(img.width(), img.height()) > edge)
        img = img.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (rotate)
        img = img.transformed(QTransform().rotate(rotate));
    if ((format == "jpg" || format == "bmp") && img.hasAlphaChannel()) {
        QImage opaque(img.size(), QImage::Format_RGB32);
        if (opaque.isNull())
            fail("内存不足，无法合成白色背景");
        opaque.fill(Qt::white);
        QPainter p(&opaque);
        p.drawImage(0, 0, img);
        p.end();
        img = opaque;
    }
    QTemporaryFile temp(dest + ".XXXXXX");
    start(temp);
    {
        QImageWriter w(&temp, format == "jpg" ? QByteArray("jpeg") : format.toLatin1());
        if (format == "jpg" || format == "webp")
            w.setQuality(quality);
        if (!w.write(img))
            fail("图片写入失败：" + w.errorString());
    }
    return commit(temp, dest, false);
}
int officeGroupSize(const QStringList &files, int first, const QString &engine) {
    if (first < 0 || first >= files.size())
        return 0;
    if (engine == nativeOffice())
        return 1;
    const auto ext = QFileInfo(files[first]).suffix().toLower();
    qint64 remaining = 32 * 1024 * 1024;
    int count = 0;
    for (int i = first; i < files.size() && count < 6; ++i) {
        const QFileInfo file(files[i]);
        if (file.suffix().toLower() != ext || file.size() <= 0 || file.size() > remaining)
            break;
        remaining -= file.size();
        ++count;
    }
    return qMax(1, count);
}

static QStringList makeLibreArguments(const QTemporaryDir &work) {
    if (!QDir(work.path()).mkpath("profile/user"))
        fail("无法创建独立的 LibreOffice 配置");
    QFile config(work.filePath("profile/user/registrymodifications.xcu"));
    const QByteArray settings = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<oor:items xmlns:oor="http://openoffice.org/2001/registry">
 <item oor:path="/org.openoffice.Office.Common/Security/Scripting">
  <prop oor:name="MacroSecurityLevel" oor:op="fuse"><value>3</value></prop>
  <prop oor:name="BlockUntrustedRefererLinks" oor:op="fuse"><value>true</value></prop>
 </item>
 <item oor:path="/org.openoffice.Office.Writer/Content/Update"><prop oor:name="Link" oor:op="fuse"><value>1</value></prop></item>
 <item oor:path="/org.openoffice.Office.Calc/Content/Update"><prop oor:name="Link" oor:op="fuse"><value>1</value></prop></item>
</oor:items>)xml";
    if (!config.open(QIODevice::WriteOnly | QIODevice::NewOnly) || config.write(settings) != settings.size() ||
        !config.flush())
        fail("无法设置宏保护");
    config.close();
    if (!QDir(work.path()).mkpath("extensions"))
        fail("无法创建独立的扩展目录");
    const QStringList args = {"-env:UserInstallation=" +
                                  QUrl::fromLocalFile(work.filePath("profile")).toString(QUrl::FullyEncoded),
                              "-env:BUNDLED_EXTENSIONS=" +
                                  QUrl::fromLocalFile(work.filePath("extensions")).toString(QUrl::FullyEncoded),
                              "--headless",
                              "--norestore",
                              "--nodefault",
                              "--nofirststartwizard",
                              "--convert-to",
                              "pdf",
                              "--outdir",
                              QDir::toNativeSeparators(work.path())};
    return args;
}

static void prepareDocument(const QString &file, const QString &src) {
#ifdef Q_OS_WIN
    if (!CopyFileW(WinFiles::wide(WinFiles::nativePath(file)), WinFiles::wide(WinFiles::nativePath(src)), TRUE))
        fail("无法创建文档副本。请检查文件和磁盘空间。");
    const auto ext = QFileInfo(src).suffix().toLower();
    if (QStringList{"docx", "xlsx", "pptx"}.contains(ext)) {
        WinOffice::inspectPackage(src);
    } else {
        QFile source(src);
        if (!source.open(QIODevice::ReadOnly) || source.size() > 512LL * 1024 * 1024)
            fail("此旧版文档不可读，或超过 512 MiB。");
        const QByteArray head = source.read(4096);
        const bool ole = head.startsWith(QByteArray::fromHex("d0cf11e0a1b11ae1"));
        const bool zip = head.startsWith("PK\x03\x04");
        if (ext == "rtf") {
            if (!head.trimmed().startsWith("{\\rtf"))
                fail("RTF 文件头不正确。");
            source.seek(0);
            QByteArray tail;
            while (!source.atEnd()) {
                QByteArray contents = (tail + source.read(65536)).toLower();
                if (contents.contains("\\object") || contents.contains("\\objdata") ||
                    contents.contains("includetext") || contents.contains("includepicture"))
                    fail("RTF 含外部对象或动态引用，已停止转换。");
                tail = contents.right(32);
            }
        } else if (QStringList{"odt", "ods", "odp"}.contains(ext)) {
            const auto type = ext == "odt" ? "text" : ext == "ods" ? "spreadsheet" : "presentation";
            if (!zip || !head.contains(QByteArray("application/vnd.oasis.opendocument.") + type))
                fail("OpenDocument 文件头与扩展名不符。");
        } else if (QStringList{"wps", "et", "dps"}.contains(ext)) {
            if (!ole && !zip)
                fail("当前金山文档格式无法识别，请另存为标准办公文档。");
        } else if (!ole)
            fail("旧版办公文档的文件头不正确。");
    }
#else
    if (!QFile::copy(file, src))
        fail("无法创建文档副本。");
#endif
}

static void runLibre(const QString &engine, const QStringList &args, const QTemporaryDir &work) {
#ifdef Q_OS_WIN
    WinOffice::run(engine, args, work.path());
#else
    QProcess proc;
    proc.setWorkingDirectory(work.path());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.start(engine, args, QIODevice::ReadOnly);
    if (!proc.waitForStarted(10000))
        fail("无法启动 LibreOffice");
    if (!proc.waitForFinished(120000)) {
        proc.kill();
        proc.waitForFinished(5000);
        fail("文档转换超时，请检查文件大小或密码保护");
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        fail("LibreOffice 转换失败，请检查文档格式");
#endif
}

QList<OfficeResult> officeToPdfs(const QStringList &files, const QString &outputDir, const QString &engine) {
    const bool native = engine == nativeOffice();
    if (files.isEmpty() || files.size() != officeGroupSize(files, 0, engine))
        fail("文档组合不受支持，请按格式和大小分批转换。");
    if (native ? !hasNativeOffice(files.first()) : !trustedOfficePath(engine))
        fail("未检测到可用引擎。请选择本机 Microsoft Office 或有官方签名的 LibreOffice。");
    QTemporaryDir work;
    if (!work.isValid())
        fail("无法创建文档转换临时目录");
    QStringList args = native ? QStringList() : makeLibreArguments(work);
    QList<OfficeResult> results(files.size());
    QStringList outputs;
    QList<int> ready;
    for (int i = 0; i < files.size(); ++i) {
        const auto &file = files[i];
        const auto base = files.size() == 1 ? QString("input") : QString("part%1").arg(i);
        outputs << work.filePath(base + ".pdf");
        try {
            requireFile(file);
            if (!isOffice(file))
                fail("请选择支持且可信的办公文档。");
            results[i].path = destination(outputDir, QFileInfo(file).completeBaseName() + ".pdf");
            const auto src = work.filePath(base + "." + QFileInfo(file).suffix().toLower());
            prepareDocument(file, src);
            ready << i;
            if (!native)
                args << QDir::toNativeSeparators(src);
        } catch (const std::exception &e) {
            results[i] = {{}, QString::fromUtf8(e.what())};
        }
    }
    if (ready.isEmpty())
        return results;
    if (native) {
#ifdef Q_OS_WIN
        const auto worker = QDir(QCoreApplication::applicationDirPath()).filePath("YFBoxOffice.exe");
        WinOffice::run(worker, {"--export-pdf", QFileInfo(files.first()).suffix().toLower()}, work.path());
#else
        fail("Microsoft Office 转换仅在 Windows 提供。");
#endif
    } else
        runLibre(engine, args, work);
    for (int i : ready) {
        try {
            QFile result(outputs.at(i));
            if (!result.open(QIODevice::ReadOnly))
                fail("未生成 PDF，请检查文档是否损坏或加密。");
            checkPdf(result);
            result.close();
            if (!result.copy(results.at(i).path))
                fail("无法保存 PDF，请检查输出目录。");
        } catch (const std::exception &e) {
            results[i] = {{}, QString::fromUtf8(e.what())};
        }
    }
    return results;
}

QString officeToPdf(const QString &file, const QString &outputDir, const QString &engine) {
    const auto row = officeToPdfs({file}, outputDir, engine).first();
    if (!row.error.isEmpty())
        fail(row.error);
    return row.path;
}
} // namespace Convert
