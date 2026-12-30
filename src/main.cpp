#include "window.h"
#include "convert.h"
#ifdef Q_OS_WIN
#include "winfiles.h"

namespace {
BOOL CALLBACK findShelf(HWND handle, LPARAM pass) {
    auto *pid = reinterpret_cast<DWORD *>(pass);
    DWORD owner = 0;
    GetWindowThreadProcessId(handle, &owner);
    if (owner != *pid || GetPropW(handle, L"YFBox.MainWindow") == nullptr)
        return TRUE;
    AllowSetForegroundWindow(owner);
    if (PostMessageW(handle, WM_APP + 117, 0, 0)) {
        *pid = 0;
        return FALSE;
    }
    return TRUE;
}
bool showRunningInstance(QLockFile &lock) {
    qint64 owner = 0;
    QString host, application;
    if (!lock.getLockInfo(&owner, &host, &application) || owner <= 0)
        return false;
    DWORD pid = DWORD(owner);
    EnumWindows(findShelf, reinterpret_cast<LPARAM>(&pid));
    return pid == 0;
}
} // namespace
#endif

int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    // On CJK desktops the default font database can load dozens of fallback
    // fonts during startup. Keep Qt's FreeType choice local to initialization.
    const bool localFontEngine = !qEnvironmentVariableIsSet("QT_QPA_PLATFORM");
    if (localFontEngine)
        qputenv("QT_QPA_PLATFORM", "windows:fontengine=freetype");
#endif
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    if (localFontEngine)
        qunsetenv("QT_QPA_PLATFORM");
#endif
    app.setApplicationName("YFBox");
    app.setApplicationVersion("0.5.1");
    app.setApplicationDisplayName("YF box");
    QTranslator qtChinese;
    if (qtChinese.load("qtbase_zh_CN", QDir(app.applicationDirPath()).filePath("translations")) ||
        qtChinese.load("qtbase_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&qtChinese);
    prepareAppearance(app);
    try {
        QCommandLineParser parser;
        parser.setApplicationDescription("YF box · 本地文件暂存和格式转换");
        parser.addOption({"portable", "将暂存文件存入程序旁的 YFBoxData 文件夹。"});
        parser.addOption({"no-tray", "关闭窗口时直接退出。"});
        parser.addOption({"main", "直接进入文件站。"});
        parser.addOption({"mini", "启动到置顶投递条。"});
        parser.addOption({"merge", "按参数顺序将图片合成一份 PDF，保留所有副本。"});
        parser.addPositionalArgument("files", "主动交给 YF box 的本地文件。", "[files...]");
        if (!parser.parse(app.arguments()))
            throw std::runtime_error("无法识别启动选项。");
        auto location = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        const auto marker = QFileInfo(QDir(app.applicationDirPath()).filePath("portable.flag"));
        if (parser.isSet("portable") || (marker.isFile() && !marker.isSymLink()))
            location = QDir(app.applicationDirPath()).filePath("YFBoxData");
        if (location.isEmpty())
            throw std::runtime_error("找不到本地用户数据目录。");
        Shelf shelf(QDir(location).filePath("shelf-v1"));
        QLockFile lock(QDir(shelf.root()).filePath("writer.lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) {
#ifdef Q_OS_WIN
            if (showRunningInstance(lock) && parser.positionalArguments().isEmpty())
                return 0;
#endif
            QMessageBox::information(nullptr, "YF box",
                                     "暂存区正在使用或无法写入。请将文件拖入已打开的窗口，或检查目录权限。");
            return 2;
        }
        shelf.load();
        Window window(shelf, !parser.isSet("no-tray"), true);
        window.launch(parser.isSet("main") || !parser.positionalArguments().isEmpty(), parser.isSet("mini"));
        QStringList pending;
        for (const auto &argument : parser.positionalArguments()) {
            const auto file = QDir::fromNativeSeparators(argument);
            if (file.startsWith("//") || (parser.isSet("merge") && !Convert::isImage(file)))
                throw std::runtime_error(
                    "请拖入本地文件。合成命令支持 PNG、JPEG、BMP、WebP、GIF 和 TIFF 的首帧。");
            pending << QFileInfo(file).absoluteFilePath();
        }
        if (!pending.isEmpty())
            window.addFiles(pending, parser.isSet("merge") ? "pdf" : "");
        return app.exec();
    } catch (const std::exception &e) {
        QMessageBox::critical(nullptr, "YF box 启动失败", QString::fromUtf8(e.what()));
        return 1;
    }
}
