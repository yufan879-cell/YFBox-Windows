#include "cache.h"
#include "winfiles.h"
#include "cache_dialog.h"
#include "visual.h"
#include <QTemporaryDir>
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <iostream>
#include <stdexcept>

namespace {
QString dialogRoot;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

QString make(const QString &root, const QString &leaf, int age = 45) {
    auto path = root + "/" + leaf;
    check(QDir().mkpath(QFileInfo(path).absolutePath()), "make cache fixture directory");
    QFile f(path);
    check(f.open(QIODevice::WriteOnly) && f.write("cache-data") == 10 && f.flush(), "cache fixture");
    auto date = QDateTime::currentDateTimeUtc().addDays(-age);
    check(f.setFileTime(date, QFileDevice::FileBirthTime) &&
              f.setFileTime(date, QFileDevice::FileModificationTime),
          "fixture age");
    f.close();
    return path;
}

QPushButton *action(QWidget *dialog, const QString &text) {
    for (auto *button : dialog->findChildren<QPushButton *>())
        if (button->text() == text && button->isEnabled())
            return button;
    return nullptr;
}

void verifyDialog(const QString &root, const QString &capture) {
    dialogRoot = root;
    const auto graphics = make(root, "D3DSCache/abc92381.bin");
    const auto browser = make(root, "Microsoft/Edge/User Data/Default/Cache/Cache_Data/f_808080");
    const auto optional = make(root, "Temp/tmp9999.tmp");
    const auto protectedFile = make(root, "Temp/论文.docx");
    const auto busy = make(root, "Google/Chrome/User Data/Default/Cache/Cache_Data/f_123456");
    bool details = false, guard = false, finished = false, confirmed = false;
    int step = 0;
    QTimer timer;
    timer.setInterval(25);
    auto stop = [&] {
        if (auto *modal = QApplication::activeModalWidget())
            modal->close();
    };
    QObject::connect(&timer, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || !dialog->windowTitle().startsWith("C 盘缓存清理"))
            return;
        auto *rescan = action(dialog, "重新扫描");
        if (!rescan)
            return;
        auto *apply = action(dialog, "一键清理");
        if (step == 0) {
            const auto boxes = dialog->findChildren<QCheckBox *>();
            if (!apply || boxes.size() != 5 || !boxes[0]->isChecked() || !boxes[1]->isChecked() ||
                boxes[2]->isEnabled() || boxes[3]->isChecked()) {
                stop();
                return;
            }
            if (!capture.isEmpty() && !dialog->grab().save(capture)) {
                stop();
                return;
            }
            boxes[0]->setChecked(false);
            boxes[1]->setChecked(false);
            if (apply->isEnabled()) {
                stop();
                return;
            }
            ++step;
            rescan->click();
            return;
        }
        if (step == 1) {
            if (!apply || !action(dialog, "明细")) {
                stop();
                return;
            }
            ++step;
            QTimer::singleShot(30, dialog, [&] {
                auto *modal = QApplication::activeModalWidget();
                if (auto *text = modal ? modal->findChild<QPlainTextEdit *>() : nullptr)
                    details = text->isReadOnly() && text->toPlainText().endsWith("abc92381.bin") &&
                              !text->toPlainText().contains(dialogRoot);
                if (modal)
                    modal->close();
            });
            action(dialog, "明细")->click();
            QTimer::singleShot(30, dialog, [&] {
                auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!prompt)
                    return;
                guard = prompt->defaultButton() && prompt->defaultButton()->text() == "取消" &&
                        prompt->text().contains("将 2 个文件移入回收站");
                prompt->reject();
            });
            apply->click();
            if (!guard || !details || !QFileInfo::exists(graphics) || !QFileInfo::exists(browser)) {
                stop();
                return;
            }
            QTimer::singleShot(30, dialog, [&] {
                auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!prompt)
                    return;
                for (auto *button : prompt->buttons())
                    if (button->text() == "移入回收站") {
                        confirmed = true;
                        button->click();
                        return;
                    }
                prompt->reject();
            });
            apply->click();
            return;
        }
        for (auto *text : dialog->findChildren<QLabel *>())
            if (text->text().contains("已清理 2 项") && text->text().contains("跳过 0 项"))
                finished = true;
        stop();
    });
    QTimer timeout;
    timeout.setInterval(10000);
    QObject::connect(&timeout, &QTimer::timeout, stop);
    timer.start();
    timeout.start();
    showCacheDialog(nullptr);
    timer.stop();
    timeout.stop();
    check(step == 2 && details && guard && confirmed && finished,
          "UI scan/preview/rescan/cancel/approval/counts");
    check(!QFileInfo::exists(graphics) && !QFileInfo::exists(browser) && QFileInfo::exists(optional) &&
              QFileInfo::exists(protectedFile) && QFileInfo::exists(busy),
          "UI protected groups and cleanup");
}
} // namespace

Cache::Plan Cache::Plan::scan(const Cache::Stop &) {
    return Cache::Plan::fixture(dialogRoot, {"chrome.exe"});
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    prepareAppearance(app);
    try {
        QTemporaryDir temp;
        check(temp.isValid(), "temporary folder");
        const auto root = temp.filePath("模拟 C 盘");
        const auto edge = QStringLiteral("Microsoft/Edge/User Data/Default/");
        const auto chrome = QStringLiteral("Google/Chrome/User Data/Default/");
        auto safe = make(root, "D3DSCache/00ab7829/8877665544332211.bin");
        auto other = make(root, "NVIDIA/GLCache/abcef123/55667788/abcdef11.toc");
        auto browser = make(root, edge + "Code Cache/js/abcd123456789abc_0");
        auto running = make(root, chrome + "Cache/Cache_Data/f_aaaaaa");
        auto optIn = make(root, "Temp/tmpABD4.tmp");
        auto changed = make(root, "D3DSCache/abcdef00.bin");
        auto locked = make(root, "D3DSCache/cdef0001.idx");
        auto prior = make(root, "D3DSCache/cdef0002.idx");
        auto hardlink = make(root, "D3DSCache/77777777.bin");
        auto alias = root + "/personal.txt";
        check(CreateHardLinkW(WinFiles::wide(WinFiles::nativePath(alias)),
                              WinFiles::wide(WinFiles::nativePath(hardlink)), nullptr),
              "hardlink setup");
        auto readonly = make(root, "AMD/DxCache/abcdef332.bin");
        check(SetFileAttributesW(WinFiles::wide(WinFiles::nativePath(readonly)), FILE_ATTRIBUTE_READONLY),
              "read-only setup");
        const QStringList protectedFiles{running,
                                         changed,
                                         locked,
                                         prior,
                                         hardlink,
                                         alias,
                                         readonly,
                                         make(root, "Temp/my report.tmp"),
                                         make(root, "Temp/tmpab12.tmp", 8),
                                         make(root, "Temp/subdir/tmp1122.tmp"),
                                         make(root, "Downloads/tmpf3cd.tmp"),
                                         make(root, "D3DSCache/abcdef12.bin", 2),
                                         make(root, "D3DSCache/private.docx"),
                                         make(root, "D3DSCache/UnknownDir/abcdef44.bin"),
                                         make(root, "YFBox/shelf-v1/files/abcdef12.bin"),
                                         make(root, "Tencent/Weixin/Cache/f_aaaaaa"),
                                         make(root, edge + "Cookies"),
                                         make(root, edge + "History"),
                                         make(root, edge + "Cache/Cache_Data/data_0"),
                                         make(root, edge + "Login Data"),
                                         make(root, edge + "Bookmarks")};
        const auto orphan = make(root, "YFBox/Jobs/yfbox-job-Abc123/content/out/中间结果.pdf");
        const auto noTag = make(root, "YFBox/Jobs/yfbox-job-Abc456/content/out/不能清理.pdf");
        const auto marker = make(root, "YFBox/Jobs/yfbox-job-Abc123/.yfbox-job");
        {
            QFile m(marker);
            check(m.open(QFile::WriteOnly | QFile::Truncate) &&
                      m.write("YFBox offline transient job v1\n") > 0 && m.flush(),
                  "marker");
            check(m.setFileTime(QDateTime::currentDateTimeUtc().addDays(-2), QFileDevice::FileModificationTime),
                  "age");
        }
        const auto plan = Cache::Plan::fixture(root, {"chrome.exe"});
        const auto &s = plan.groups();
        check(s.size() == 5 && s[0].count == 5 && s[0].bytes == 50 && s[1].count == 1 && s[2].count == 0 &&
                  !s[2].unavailable.isEmpty() && s[3].count == 1 && !s[3].suggested,
              "scan scope");
        check(s[4].count == 1 && plan.clean({4}).removed == 1 && !QFileInfo::exists(orphan) &&
                  QFileInfo::exists(noTag) && QFileInfo::exists(marker),
              "old, marked job files only");
        check(plan.preview(0, 3).size() == 3 && plan.preview(1).first().endsWith("_0"), "preview");
        check(plan.clean({}).stopped && QFileInfo::exists(safe), "empty selection");
        check(plan.clean({0, 1, 3}, std::make_shared<std::atomic_bool>(true)).stopped &&
                  QFileInfo::exists(safe),
              "stop");
        {
            QFile newData(changed);
            check(newData.open(QIODevice::Append) && newData.write("new") == 3, "edit");
        }
        check(QFile::rename(prior, prior + ".old"), "replace");
        make(root, "D3DSCache/cdef0002.idx");
        WinFiles::Handle hold(CreateFileW(WinFiles::wide(WinFiles::nativePath(locked)), GENERIC_READ, 0,
                                          nullptr, OPEN_EXISTING, 0, nullptr));
        check(bool(hold), "lock fixture");
        const auto result = plan.clean({0, 1, 2});
        check(result.removed == 3 && result.bytes == 30 && result.skipped == 3 && !result.stopped,
              "result accounting");
        check(!QFileInfo::exists(safe) && !QFileInfo::exists(other) && !QFileInfo::exists(browser),
              "clean only selected");
        check(QFileInfo::exists(optIn), "optional tmp");
        check(plan.clean({3}).removed == 1 && !QFileInfo::exists(optIn), "explicit opt-in tmp");
        for (const auto &path : protectedFiles)
            check(QFileInfo::exists(path), "protected file lost");
        check(plan.clean({0}).removed == 0, "stale plan reused");
        hold.reset();
        SetFileAttributesW(WinFiles::wide(WinFiles::nativePath(readonly)), FILE_ATTRIBUTE_NORMAL);
        verifyDialog(temp.filePath("仅限窗口验收"), app.arguments().value(1));
        std::cout
            << "PASS: cache UI details, opt-out, rescan, cancel, explicit confirmation, 2 removed + 3 kept\n";
        std::cout
            << "PASS: cache preview, 3 removed + 3 skipped, opt-in temp, 21 protected, no real user cache\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Cache FAIL: " << e.what() << '\n';
        return 1;
    }
}
