#include "native_helpers.h"
namespace {
std::wstring objectName(HANDLE h) {
    wchar_t name[512]{};
    DWORD required{};
    check(GetUserObjectInformationW(h, UOI_NAME, name, sizeof(name), &required) && name[0], "station name");
    return name;
}
std::wstring stationAndDesktop() {
    auto station = GetProcessWindowStation();
    auto name = objectName(station);
    auto desktop = objectName(GetThreadDesktop(GetCurrentThreadId()));
    USEROBJECTFLAGS flags{};
    DWORD required{};
    check(_wcsicmp(name.c_str(), L"WinSta0") && desktop.rfind(L"YFBoxTest-", 0) == 0 &&
              GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), &required) &&
              !(flags.dwFlags & WSF_VISIBLE),
          "Refusing visible or unidentified station");
    return name + L"\\" + desktop;
}
void sendPayload(UINT fmt, const QByteArray &d) {
    auto mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, d.size());
    check(mem != nullptr, "allocation");
    void *p = GlobalLock(mem);
    check(p != nullptr, "lock");
    memcpy(p, d.constData(), d.size());
    GlobalUnlock(mem);
    check(SetClipboardData(fmt, mem) != nullptr, "write format");
}
void smallPreview() {
    BITMAPINFOHEADER b{};
    b.biSize = sizeof(b);
    b.biPlanes = 1;
    b.biWidth = 15;
    b.biHeight = 7;
    b.biBitCount = 32;
    b.biSizeImage = 15 * 7 * 4;
    sendPayload(CF_DIB, QByteArray(reinterpret_cast<const char *>(&b), sizeof(b)) +
                            QByteArray(int(b.biSizeImage), '\x6e'));
}
int client(const QStringList &a) {
    const auto actual = stationAndDesktop();
    check(a.size() >= 4 && a.at(2).toStdWString() == actual, "child must run on parent's private station");
    const auto mode = a.at(3);
    HWND owner = CreateWindowW(L"STATIC", L"YFBox Fixture", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    check(owner != nullptr, "fixture window");
    check(OpenClipboard(owner) != FALSE, "fixture clipboard");
    const auto fmt = RegisterClipboardFormatW(L"Preferred DropEffect");
    if (mode == "in-files" || mode == "in-virtual" || mode == "in-png") {
        check(EmptyClipboard() != FALSE, "fixture clear");
        if (mode == "in-files") {
            DROPFILES drop{};
            drop.pFiles = sizeof(drop);
            drop.fWide = TRUE;
            QByteArray payload(reinterpret_cast<const char *>(&drop), sizeof(drop));
            for (auto &file : a.mid(4)) {
                auto win = QDir::toNativeSeparators(file).toStdWString();
                payload.append(reinterpret_cast<const char *>(win.c_str()), (win.size() + 1) * sizeof(wchar_t));
            }
            payload.append(QByteArray(2, '\0'));
            sendPayload(CF_HDROP, payload);
            DWORD effect = DROPEFFECT_MOVE;
            sendPayload(fmt, QByteArray(reinterpret_cast<const char *>(&effect), sizeof(effect)));
            smallPreview();
        } else if (mode == "in-virtual") {
            FILEGROUPDESCRIPTORW group{};
            group.cItems = 1;
            wcscpy(group.fgd[0].cFileName, L"Fixture only.docx");
            sendPayload(RegisterClipboardFormatW(L"FileGroupDescriptorW"),
                        QByteArray(reinterpret_cast<const char *>(&group), sizeof(group)));
            smallPreview();
        } else {
            sendPayload(RegisterClipboardFormatW(L"PNG"), read(a.at(4)));
        }
    } else if (mode == "out-files") {
        const auto drop = HDROP(GetClipboardData(CF_HDROP));
        check(drop != nullptr && DragQueryFileW(drop, 0xffffffffu, nullptr, 0) == 2, "two files in client");
        for (int i = 0; i < 2; i++) {
            wchar_t win[32768]{};
            check(DragQueryFileW(drop, i, win, 32768) > 0, "name readable");
            auto path = QDir::fromNativeSeparators(QString::fromWCharArray(win));
            check(path == a.at(i + 4) && read(path) == read(a.at(i + 6)), "external copy order and bytes");
        }
        auto handle = GetClipboardData(fmt);
        const auto p = static_cast<const DWORD *>(handle ? GlobalLock(handle) : nullptr);
        check(p && *p == DROPEFFECT_COPY, "outgoing effect must be copy");
        GlobalUnlock(handle);
    } else if (mode == "out-pixels") {
        check(!IsClipboardFormatAvailable(CF_HDROP), "pixels with stray file");
        auto handle = GetClipboardData(CF_DIB);
        auto p = static_cast<BITMAPINFOHEADER *>(handle ? GlobalLock(handle) : nullptr);
        check(p && p->biWidth == 243 && std::abs(p->biHeight) == 101, "exported DIB dimensions");
        GlobalUnlock(handle);
    } else
        throw std::runtime_error("unknown client operation");
    check(CloseClipboard() != FALSE, "close clipboard");
    DestroyWindow(owner);
    return 0;
}
void outside(const QString &mode, const QStringList &args = {}) {
    auto full = stationAndDesktop();
    const auto exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    auto line = L"\"" + exe + L"\" --client \"" + full + L"\" " + mode.toStdWString();
    for (auto &s : args) {
        check(!s.contains('"'), "unexpected quote");
        line += L" \"" + s.toStdWString() + L"\"";
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.lpDesktop = full.data();
    PROCESS_INFORMATION proc{};
    check(CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                         &startup, &proc),
          "spawn child on private station");
    WinFiles::Handle process(proc.hProcess), thread(proc.hThread);
    QElapsedTimer timer;
    timer.start();
    while (WaitForSingleObject(process.get(), 3) == WAIT_TIMEOUT) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 15);
        check(timer.elapsed() < 15000, "child timeout");
    }
    DWORD status = 123;
    check(GetExitCodeProcess(process.get(), &status) && !status, "external clipboard case");
    QCoreApplication::processEvents();
    std::cout << "PASS: Win32 child " << mode.toStdString() << std::endl;
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc > 1 && std::string(argv[1]) == "--client") {
            stationAndDesktop();
            QCoreApplication app(argc, argv);
            return client(app.arguments());
        }
        isolate();
        stationAndDesktop();
        QApplication app(argc, argv);
        check(app.platformName() == "windows", "windows QPA required");
        prepareAppearance(app);
        QTemporaryDir temp;
        check(temp.isValid(), "new test folder");
        QDir samples(app.arguments().at(1));
        const auto file0 = temp.filePath("多选 01 一.png"), file1 = temp.filePath("资料 二 图.jpg");
        check(QFile::copy(samples.filePath("试卷 01.png"), file0) &&
                  QFile::copy(samples.filePath("试卷 02.jpg"), file1),
              "sample copies");
        Shelf shelf(temp.filePath("隔离暂存"));
        shelf.load();
        Window window(shelf, false);
        window.show();
        window.showMini();
        settle(window);
        outside("in-files", {file1, file0});
        shortcut(window, QKeySequence("Ctrl+V"));
        settle(window);
        const auto files = shelf.paths(window.ids());
        check(files.size() == 2 && read(files[0]) == read(file1) && read(files[1]) == read(file0),
              "mixed HDROP and DIB");
        std::cout
            << "PASS: two Unicode names with spaces retained, files won over thumbnail, cut request copied"
            << std::endl;
        click(window, "展开");
        settle(window);
        shortcut(window, QKeySequence("Ctrl+C"));
        settle(window);
        outside("out-files", {files[0], files[1], file1, file0});
        std::cout
            << "PASS: independent Win32 consumer received reversed two-file sequence, exact bytes, copy effect"
            << std::endl;
        outside("in-virtual");
        const auto *mime = app.clipboard()->mimeData();
        const bool rejected = Transfer::classify(mime) == Transfer::Content::Unavailable;
        shortcut(window, QKeySequence("Ctrl+V"));
        settle(window);
        app.clipboard()->clear();
        check(rejected, "virtual thumbnail misidentified");
        check(shelf.items().size() == 2, "false receipt");
        std::cout << "PASS: FileGroupDescriptorW + CF_DIB did not become a partial attachment" << std::endl;
        QImage image(243, 101, QImage::Format_ARGB32);
        image.fill(QColor(17, 137, 218, 255));
        image.setPixelColor(4, 3, QColor(12, 42, 231, 128));
        const auto png = temp.filePath("合成像素.png");
        check(image.save(png), "create PNG fixture");
        outside("in-png", {png});
        shortcut(window, QKeySequence("Ctrl+V"));
        settle(window);
        const auto list = shelf.items();
        check(list.size() == 3 && list.last().kind == "shot", "PNG-only clipboard image");
        QImage restored(list.last().path);
        check(restored.size() == image.size() && restored.pixelColor(4, 3) == image.pixelColor(4, 3),
              "PNG transparency");
        std::cout << "PASS: native PNG-only input retained dimensions and alpha" << std::endl;
        shortcut(window, QKeySequence("Ctrl+Shift+C"));
        settle(window);
        outside("out-pixels");
        std::cout << "PASS: independent reader got 243x101 CF_DIB only, both source files still match"
                  << std::endl;
        check(read(files[0]) == read(file1) && read(files[1]) == read(file0), "source changed");
        app.clipboard()->clear();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAILED: " << e.what() << " system " << GetLastError() << std::endl;
        return 1;
    }
}
