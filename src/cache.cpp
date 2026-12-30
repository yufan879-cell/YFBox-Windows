#include "cache.h"
#include "shelf.h"
#include <QFile>
#include <QDateTime>
#include <QUuid>
#include "winfiles.h"
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <shlobj.h>
#include <tlhelp32.h>

namespace Cache {
namespace {
using namespace WinFiles;

enum Kind { Shader, Edge, Chrome, Temp, Jobs };
struct Rule {
    Kind group;
    QString folder;
    int depth;
    int days;
    QRegularExpression name;
};

const QList<Rule> &rules() {
    static const QList<Rule> list = [] {
        const auto pattern = [](const char *p) {
            return QRegularExpression(QString::fromLatin1(p), QRegularExpression::CaseInsensitiveOption);
        };
        const auto shader =
            pattern(R"(^[a-f0-9_-]{8,128}\.(?:bin|idx|cache|toc|parc|pdbcache|dxcache|glcache|vkcache)$)");
        const auto web = pattern(R"(^(?:f_[a-f0-9]{6,12}|[a-f0-9]{16}_[012s])$)");
        QList<Rule> r;
        for (const auto &dir : {"D3DSCache", "NVIDIA/DXCache", "NVIDIA/GLCache",
                                "NVIDIA/PerDriverVersion/DXCache", "AMD/DxCache", "AMD/GLCache", "AMD/VkCache"})
            r.append({Shader, QString::fromLatin1(dir), 2, 7, shader});
        for (auto kind : {Edge, Chrome}) {
            const QString base =
                kind == Edge ? "Microsoft/Edge/User Data/Default/" : "Google/Chrome/User Data/Default/";
            for (const auto &dir : {"Cache/Cache_Data", "Code Cache/js", "Code Cache/wasm"})
                r.append({kind, base + dir, 0, 7, web});
        }
        r.append(
            {Temp, "Temp", 0, 30,
             pattern(
                 R"(^(?:tmp[a-f0-9]{4,16}|[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12})\.tmp$)")});
        r.append({Jobs, "YFBox/Jobs", 6, 1, pattern(R"(^[^/]+$)")});
        return r;
    }();
    return list;
}

#ifndef YFBOX_CACHE_FIXTURES
QString userBase() {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &folder)))
        return {};
    const auto path = QDir::fromNativeSeparators(QString::fromWCharArray(folder));
    CoTaskMemFree(folder);
    if (!path.startsWith("C:/", Qt::CaseInsensitive) || path.size() < 7 ||
        GetDriveTypeW(L"C:\\") != DRIVE_FIXED || !ordinaryFolder(path))
        return {};
    return path;
}

QSet<QString> runningBrowsers() {
    QSet<QString> busy;
    Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    if (!snap || !Process32FirstW(snap.get(), &p))
        return {"msedge.exe", "chrome.exe"};
    do {
        const auto exe = QString::fromWCharArray(p.szExeFile).toLower();
        if (exe == "msedge.exe" || exe == "chrome.exe")
            busy.insert(exe);
    } while (Process32NextW(snap.get(), &p));
    if (GetLastError() != ERROR_NO_MORE_FILES)
        return {"msedge.exe", "chrome.exe"};
    return busy;
}

#endif
bool inUse(Kind group, const QSet<QString> &busy) {
    return (group == Edge && busy.contains("msedge.exe")) || (group == Chrome && busy.contains("chrome.exe"));
}

bool allowedFolderName(const QString &name) {
    static const QRegularExpression hash(R"(^[0-9a-fA-F_-]{4,128}$)");
    return hash.match(name).hasMatch();
}

bool jobPath(const QStringList &parts) {
    static const QRegularExpression job("^yfbox-job-[A-Za-z0-9]{6}$");
    static const QRegularExpression sub(R"(^(?:out|rendered|pages|ocr|(?:step|docs|img)-[0-9]{1,4})$)");
    if (parts.isEmpty() || !job.match(parts.first()).hasMatch())
        return false;
    if (parts.size() > 1 && parts[1] != "content")
        return false;
    for (int j = 2; j < parts.size(); ++j)
        if (!sub.match(parts[j]).hasMatch())
            return false;
    return true;
}
bool oldMarker(const QString &base, const QString &relative) {
    const auto dir = base + "/" + relative.section('/', 0, 2);
    if (!ordinaryFolder(dir))
        return false;
    const auto marker = dir + "/.yfbox-job";
    const auto flags = GetFileAttributesW(wide(nativePath(marker)));
    if (flags == INVALID_FILE_ATTRIBUTES || flags & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
        return false;
    QFile f(marker);
    if (!f.open(QFile::ReadOnly) || f.read(60) != "YFBox offline transient job v1\n")
        return false;
    const QFileInfo meta(marker);
    const auto when = QDateTime::currentDateTimeUtc().addDays(-1);
    return meta.birthTime().isValid() && meta.birthTime() < when && meta.lastModified() < when;
}

bool allowedName(const QString &relative, const Rule &rule) {
    if (!relative.startsWith(rule.folder + "/"))
        return false;
    const auto components = relative.mid(rule.folder.size() + 1).split('/');
    if (components.size() > rule.depth + 1)
        return false;
    if (rule.group == Jobs)
        return components.size() >= 3 && jobPath(components.mid(0, components.size() - 1)) &&
               Shelf::validName(components.last()) && components.last() != ".yfbox-job";
    for (int i = 0; i < components.size() - 1; ++i)
        if (!allowedFolderName(components.at(i)))
            return false;
    return rule.name.match(components.last()).hasMatch();
}

quint64 joined(DWORD hi, DWORD lo) {
    return quint64(hi) << 32 | lo;
}
quint64 ticks(FILETIME t) {
    return joined(t.dwHighDateTime, t.dwLowDateTime);
}
bool stopped(const Stop &stop) {
    return stop && stop->load();
}
} // namespace

bool Plan::examine(Entry &entry, bool erase) const {
    if (entry.rule < 0 || entry.rule >= rules().size())
        return false;
    const auto &rule = rules()[entry.rule];
    if (!allowedName(entry.relative, rule) || (rule.group == Jobs && !oldMarker(base, entry.relative)))
        return false;
    const auto path = base + "/" + entry.relative;
    if (!ordinaryFolder(QFileInfo(path).absolutePath()))
        return false;
    // Recheck the preview identity under an exclusive handle. The Shell guard
    // subsequently matches the same identity before consenting to a recycle.
    Handle file(CreateFileW(wide(nativePath(path)), FILE_READ_ATTRIBUTES | (erase ? DELETE : 0), 0, nullptr,
                            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    constexpr DWORD protectedBits = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM |
                                    FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_SPARSE_FILE;
    if (!file || !inspect(file.get(), info) || info.nNumberOfLinks != 1 ||
        (info.dwFileAttributes & protectedBits) || !matchesPath(file.get(), path) ||
        !GetFileInformationByHandleEx(file.get(), FileBasicInfo, &basic, sizeof(basic)))
        return false;
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const auto written = ticks(info.ftLastWriteTime);
    const auto born = ticks(info.ftCreationTime);
    const auto cutoff = ticks(now) - quint64(rule.days) * 24 * 3600 * 10000000;
    if (!written || written > cutoff || !born || born > cutoff)
        return false;
    const auto bytes = qint64(joined(info.nFileSizeHigh, info.nFileSizeLow));
    if (bytes <= 0 || bytes > qint64(2) * 1024 * 1024 * 1024)
        return false;
    const auto changed = quint64(basic.ChangeTime.QuadPart);
    const auto fileId = joined(info.nFileIndexHigh, info.nFileIndexLow);
    if (!erase) {
        entry.volume = info.dwVolumeSerialNumber;
        entry.fileId = fileId;
        entry.written = written;
        entry.created = born;
        entry.changed = changed;
        entry.bytes = bytes;
        return true;
    }
    if (entry.volume != info.dwVolumeSerialNumber || entry.fileId != fileId || entry.written != written ||
        entry.created != born || entry.changed != changed || entry.bytes != bytes)
        return false;
    const auto expected = identity(info);
    file.reset();
#ifdef YFBOX_CACHE_FIXTURES
    // Keep test artefacts inside the disposable fixture. Do not touch the user's bin.
    const auto dest = base + "/fixture-recycled-" + QUuid::createUuid().toString(QUuid::Id128);
    return MoveFileW(wide(nativePath(path)), wide(nativePath(dest))) != FALSE;
#else
    return WinFiles::recycle(path, expected);
#endif
}

Plan Plan::collect(const QString &root, const Stop &stop, const QSet<QString> &busy) {
    Plan plan;
    plan.base = root;
    plan.summaries = {{"图形着色器", "DirectX、NVIDIA、AMD · 7 天前"},
                      {"Microsoft Edge", "默认配置的网页及代码缓存 · 7 天前"},
                      {"Google Chrome", "默认配置的网页及代码缓存 · 7 天前"},
                      {"临时文件", "仅 Temp 顶层的特定 .tmp · 30 天前", {}, false},
                      {"转换临时文件", "仅限带任务标记的 YF box 中间文件 · 24 小时前"}};
    if (root.isEmpty() || !ordinaryFolder(root)) {
        plan.warning = "当前用户的本地数据目录不在 C 盘，或目录包含链接。未扫描。";
        return plan;
    }
    for (int i = 0; i < rules().size(); ++i) {
        const auto &rule = rules()[i];
        auto &group = plan.summaries[rule.group];
        if (inUse(rule.group, busy)) {
            group.unavailable = "浏览器运行中，已跳过";
            continue;
        }
        QStringList pending{rule.folder};
        while (!pending.isEmpty()) {
            const auto folder = pending.takeLast();
            if (!ordinaryFolder(root + "/" + folder))
                continue;
            QDirIterator it(root + "/" + folder,
                            QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
            while (it.hasNext()) {
                if (stopped(stop)) {
                    plan.warning = "扫描已停止，没有清理文件。";
                    return plan;
                }
                if (plan.entries.size() >= 50000) {
                    plan.warning = "仅列出前 5 万项。清理后可重新扫描。";
                    plan.complete = true;
                    return plan;
                }
                const auto f = it.nextFileInfo();
                const auto relative = folder + "/" + f.fileName();
                if (f.isDir()) {
                    if (folder.count('/') - rule.folder.count('/') < rule.depth &&
                        (rule.group == Jobs ? (jobPath(relative.mid(rule.folder.size() + 1).split('/')) &&
                                               oldMarker(root, relative))
                                            : allowedFolderName(f.fileName())) &&
                        !f.isJunction())
                        pending << relative;
                    continue;
                }
                if (!rule.name.match(f.fileName()).hasMatch())
                    continue;
                Entry entry{relative, i};
                if (!plan.examine(entry, false))
                    continue;
                ++group.count;
                group.bytes += entry.bytes;
                plan.entries.append(std::move(entry));
            }
        }
    }
    plan.complete = true;
    return plan;
}

#ifndef YFBOX_CACHE_FIXTURES
Plan Plan::scan(const Stop &stop) {
    return collect(userBase(), stop, runningBrowsers());
}
#else
// The fixture executable provides scan() against a fresh temporary directory.
Plan Plan::fixture(const QString &root, const QSet<QString> &busy) {
    auto plan = collect(root, {}, busy);
    plan.fixtureBusy = busy;
    return plan;
}
#endif

QStringList Plan::preview(int group, int limit) const {
    QStringList result;
    for (const auto &item : entries) {
        if (result.size() >= limit)
            break;
        if (rules()[item.rule].group == group)
            result.append(QDir::toNativeSeparators(item.relative));
    }
    return result;
}

Result Plan::clean(const QSet<int> &selected, const Stop &stop) const {
    Result result;
    if (!complete || selected.isEmpty() || base.isEmpty()) {
        result.stopped = true;
        return result;
    }
#ifdef YFBOX_CACHE_FIXTURES
    const auto busy = fixtureBusy;
#else
    if (base != userBase()) {
        result.stopped = true;
        return result;
    }
    auto busy = runningBrowsers();
    QElapsedTimer lastCheck;
    lastCheck.start();
#endif
    for (auto entry : entries) {
        if (stopped(stop)) {
            result.stopped = true;
            break;
        }
        const auto group = rules()[entry.rule].group;
        if (!selected.contains(group))
            continue;
#ifndef YFBOX_CACHE_FIXTURES
        if ((group == Chrome || group == Edge) && lastCheck.elapsed() >= 250) {
            busy.unite(runningBrowsers());
            lastCheck.restart();
        }
#endif
        if (inUse(group, busy) || !examine(entry, true)) {
            ++result.skipped;
            continue;
        }
        ++result.removed;
        result.bytes += entry.bytes;
    }
    return result;
}
} // namespace Cache
