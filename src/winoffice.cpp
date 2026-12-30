#include "winoffice.h"
#include "winfiles.h"
#include <tlhelp32.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QProcessEnvironment>
#include <QElapsedTimer>
#include <stdexcept>

namespace {
using namespace WinFiles;
QString quote(const QString &value) {
    if (value.contains('"') || value.contains(QChar::Null) || value.endsWith('\\'))
        throw std::runtime_error("文档转换路径无效。");
    return '"' + value + '"';
}
} // namespace

bool WinOffice::trustedLibreOffice(const QString &path) {
    const QFileInfo f(path);
    if (!f.isAbsolute() || !localDrive(path) || !ordinaryFolder(f.absolutePath()) ||
        (f.fileName().toLower() != "soffice.com" && f.fileName().toLower() != "soffice.exe"))
        return false;
    for (const auto &name : {f.fileName(), QString("soffice.bin"), QString("mergedlo.dll")}) {
        const auto part = f.dir().filePath(name);
        const DWORD attr = GetFileAttributesW(wide(nativePath(part)));
        if (attr == INVALID_FILE_ATTRIBUTES ||
            (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
            verifiedPublisher(part) != "The Document Foundation")
            return false;
    }
    return true;
}

bool WinOffice::supports(const QString &file) {
    const auto ext = QFileInfo(file).suffix().toLower();
    const auto prog = ext == "docx" ? "Word" : ext == "xlsx" ? "Excel" : ext == "pptx" ? "PowerPoint" : nullptr;
    if (!prog)
        return false;
    const auto helper = QDir(QCoreApplication::applicationDirPath()).filePath("YFBoxOffice.exe");
    if (!QFileInfo(helper).isFile() || QFileInfo(helper).isSymLink())
        return false;
    const QSettings registry("HKEY_CLASSES_ROOT\\" + QString(prog) + ".Application\\CLSID",
                             QSettings::NativeFormat);
    const auto clsid = registry.value("Default").toString();
    if (clsid.isEmpty())
        return false;
    const QSettings server("HKEY_CLASSES_ROOT\\CLSID\\" + clsid + "\\LocalServer32", QSettings::NativeFormat);
    const auto command = server.value("Default").toString();
    const auto pos = command.indexOf(".exe", 0, Qt::CaseInsensitive);
    if (pos < 0)
        return false;
    auto executable = command.left(pos + 4).trimmed();
    if (executable.startsWith('"'))
        executable.remove(0, 1);
    if (!localDrive(executable) || !QFileInfo(executable).isFile())
        return false;
    Handle processes(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    if (!processes || !Process32FirstW(processes.get(), &p))
        return false;
    const auto name = QFileInfo(executable).fileName();
    do {
        if (name.compare(QString::fromWCharArray(p.szExeFile), Qt::CaseInsensitive) == 0)
            return false;
    } while (Process32NextW(processes.get(), &p));
    for (auto root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        wchar_t data[2048]{};
        DWORD size = sizeof(data);
        const auto status =
            RegGetValueW(root, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers",
                         wide(QDir::toNativeSeparators(executable)), RRF_RT_REG_SZ, nullptr, data, &size);
        if (status == ERROR_SUCCESS &&
            QString::fromWCharArray(data).contains("RUNASADMIN", Qt::CaseInsensitive))
            return false;
    }
    return true;
}

void WinOffice::run(const QString &engine, const QStringList &arguments, const QString &directory,
                    int timeoutMs, const std::function<bool()> &poll) {
    const auto exe = QDir::toNativeSeparators(engine);
    const auto cwd = QDir::toNativeSeparators(directory);
    QString line = quote(exe);
    for (const auto &arg : arguments)
        line += " " + quote(arg);
    std::wstring command = line.toStdWString();
    // Start suspended, assign to a unique job and only then allow the engine to run.
    // A timeout, a crashed parent or an exception cannot leave soffice.bin orphaned.
    Handle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    const bool helper = engine.endsWith("/python.exe", Qt::CaseInsensitive) ||
                        engine.endsWith("/YFBoxTools.exe", Qt::CaseInsensitive);
    if (helper) {
        limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.JobMemoryLimit = SIZE_T(1536) * 1024 * 1024;
    }
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        throw std::runtime_error("无法创建独立的文档转换任务。");
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring variables;
    if (!engine.endsWith("YFBoxOffice.exe", Qt::CaseInsensitive)) {
        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto &key : {"SAL_DISABLESKIA", "SAL_DISABLE_OPENCL", "SAL_DISABLEGL"})
            env.insert(key, "1");
        if (helper) {
            for (const auto &key : env.keys())
                if (key.startsWith("PYTHON", Qt::CaseInsensitive) ||
                    key.startsWith("FFREPORT", Qt::CaseInsensitive))
                    env.remove(key);
            env.insert("TEMP", cwd);
            env.insert("TMP", cwd);
            const auto windows = env.value("SystemRoot");
            env.insert("PATH", windows + "\\System32;" + windows);
        }
        auto values = env.toStringList();
        values.sort(Qt::CaseInsensitive);
        for (const auto &value : values) {
            variables += value.toStdWString();
            variables += L'\0';
        }
        variables += L'\0';
    }
    if (!CreateProcessW(wide(exe), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
                        variables.empty() ? nullptr : variables.data(), wide(cwd), &startup, &pi))
        throw std::runtime_error("无法启动办公转换引擎。");
    Handle process(pi.hProcess), thread(pi.hThread);
    if (!AssignProcessToJobObject(job.get(), process.get()) || ResumeThread(thread.get()) == DWORD(-1)) {
        TerminateProcess(process.get(), 1);
        WaitForSingleObject(process.get(), 5000);
        throw std::runtime_error("无法隔离办公转换进程，操作已停止。");
    }
    DWORD waited = WAIT_TIMEOUT;
    bool stopped = false;
    QElapsedTimer timer;
    timer.start();
    do {
        waited = WaitForSingleObject(process.get(), DWORD(poll ? qMin(timeoutMs, 180) : timeoutMs));
        if (waited != WAIT_TIMEOUT || !poll)
            break;
        if (!poll()) {
            stopped = true;
            break;
        }
    } while (timer.elapsed() < timeoutMs);
    if (waited != WAIT_OBJECT_0) {
        TerminateJobObject(job.get(), 1);
        WaitForSingleObject(process.get(), 5000);
        for (int t = 0; t < 100; ++t) {
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
            if (!QueryInformationJobObject(job.get(), JobObjectBasicAccountingInformation, &info, sizeof(info),
                                           nullptr) ||
                !info.ActiveProcesses)
                break;
            Sleep(30);
        }
        if (stopped)
            throw std::runtime_error("任务已取消，原件保持不变。");
        throw std::runtime_error("转换超时，已停止本次任务。请核对文件或更换引擎。");
    }
    DWORD code = 1;
    if (!GetExitCodeProcess(process.get(), &code))
        throw std::runtime_error("无法读取转换任务结果。");
    if (!code)
        return;
    if (engine.endsWith("YFBoxOffice.exe", Qt::CaseInsensitive)) {
        switch (code) {
            case 20:
                throw std::runtime_error(
                    "相应 Office 程序正在使用。为避免干扰，请在保存并关闭后重试，或改用 LibreOffice。");
            case 21:
                throw std::runtime_error(
                    "无法使用本机 Microsoft Office，请先完成其首次启动，或改用 LibreOffice。");
            case 22:
                throw std::runtime_error(
                    "Microsoft Office 无法打开此文档，请检查格式、受保护视图或改用 LibreOffice。");
            case 23:
                throw std::runtime_error(
                    "Microsoft Office 无法导出 PDF。请检查授权和打印区域，或改用 LibreOffice。");
            default:
                throw std::runtime_error("Microsoft Office 转换未完成。");
        }
    }
    if (helper)
        throw std::runtime_error("本地组件未完成转换。请检查输入格式及可用内存。");
    throw std::runtime_error("LibreOffice 转换失败，请核对文档格式。");
}
