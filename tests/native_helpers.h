#pragma once
// Intentionally abort before any clipboard operation unless Win32 confirms a
// private, non-interactive window station. Never access the user's clipboard.
#include "window.h"
#include "transfer.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <iostream>
#include <vector>

namespace {
void check(bool v, const char *msg) {
    if (!v)
        throw std::runtime_error(msg);
}
void require(HRESULT hr, const char *msg) {
    if (FAILED(hr)) {
        std::cerr << msg << " HRESULT " << std::hex << unsigned(hr) << std::dec << std::endl;
        throw std::runtime_error(msg);
    }
}
template <class T> struct Ref {
    T *ptr = nullptr;
    ~Ref() {
        if (ptr)
            ptr->Release();
    }
    T *operator->() const { return ptr; }
};
void isolate() {
    // Request the Windows-assigned noninteractive station for this logon.
    // Refuse the visible station and any pre-existing clipboard owner or data.
    const auto initial = GetProcessWindowStation();
    const auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
    if (!station)
        throw std::runtime_error("CreateWindowStation error " + std::to_string(GetLastError()));
    if (!SetProcessWindowStation(station))
        throw std::runtime_error("SetProcessWindowStation error " + std::to_string(GetLastError()));
    const auto desktopName = L"YFBoxTest-" + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop)
        throw std::runtime_error("CreateDesktop error " + std::to_string(GetLastError()));
    if (!SetThreadDesktop(desktop))
        throw std::runtime_error("SetThreadDesktop error " + std::to_string(GetLastError()));
    wchar_t actual[128]{};
    USEROBJECTFLAGS flags{};
    DWORD required = 0;
    const auto current = GetProcessWindowStation();
    check(current != initial &&
              GetUserObjectInformationW(current, UOI_NAME, actual, sizeof(actual), &required) && actual[0] &&
              _wcsicmp(actual, L"WinSta0") != 0 &&
              GetUserObjectInformationW(current, UOI_FLAGS, &flags, sizeof(flags), &required) &&
              !(flags.dwFlags & WSF_VISIBLE),
          "clipboard isolation not proven");
    check(GetClipboardOwner() == nullptr && CountClipboardFormats() == 0,
          "nonempty station, refusing clipboard test");
    std::cout << "PASS: non-interactive station, fresh desktop and empty clipboard verified\n" << std::flush;
}

void settle(Window &window, int timeoutMs = 15000) {
    QElapsedTimer timer;
    timer.start();
    while (window.isWorking() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    check(!window.isWorking(), "worker timeout");
    QCoreApplication::processEvents();
}
void shortcut(Window &w, const QKeySequence &key) {
    for (auto *action : w.findChildren<QShortcut *>())
        if (action->key() == key) {
            check(action->isEnabled(), "shortcut disabled");
            QShortcutEvent event(key, action);
            QApplication::sendEvent(action, &event);
            return;
        }
    throw std::runtime_error("missing shortcut");
}
void click(Window &w, const QString &name) {
    for (auto *b : w.findChildren<QPushButton *>())
        if (b->isVisible() && b->text() == name) {
            check(b->isEnabled(), "button disabled");
            b->click();
            return;
        }
    throw std::runtime_error("missing button");
}
QByteArray read(const QString &file) {
    QFile f(file);
    check(f.open(QIODevice::ReadOnly), "read synthetic sample");
    return f.readAll();
}
void putDib(HWND owner) {
    QImage screenshot(243, 101, QImage::Format_RGB32);
    screenshot.fill(QColor("#F2C40B"));
    screenshot.setPixelColor(4, 3, Qt::blue);
    QByteArray bmp;
    QBuffer out(&bmp);
    check(out.open(QIODevice::WriteOnly) && screenshot.save(&out, "BMP"), "DIB encode");
    const auto dib = bmp.mid(14);
    const auto mem = GlobalAlloc(GMEM_MOVEABLE, SIZE_T(dib.size()));
    check(mem != nullptr, "DIB memory");
    auto *p = GlobalLock(mem);
    check(p != nullptr, "DIB global lock");
    memcpy(p, dib.constData(), size_t(dib.size()));
    GlobalUnlock(mem);
    check(OpenClipboard(owner) != FALSE, "DIB clipboard open");
    check(EmptyClipboard() && SetClipboardData(CF_DIB, mem) && CloseClipboard(), "DIB clipboard set");
    QCoreApplication::processEvents();
}
void shellClipboard(const QStringList &files) {
    std::vector<PCIDLIST_ABSOLUTE> items;
    for (const auto &file : files) {
        PIDLIST_ABSOLUTE item = nullptr;
        require(SHParseDisplayName(WinFiles::wide(QDir::toNativeSeparators(file)), nullptr, &item, 0, nullptr),
                "Shell absolute ID list");
        items.push_back(item);
    }
    Ref<IShellItemArray> array;
    require(SHCreateShellItemArrayFromIDLists(UINT(items.size()), items.data(), &array.ptr),
            "Shell item array");
    for (auto *p : items)
        CoTaskMemFree(const_cast<PIDLIST_ABSOLUTE>(p));
    Ref<IDataObject> data;
    require(array->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data.ptr)), "Shell file data object");
    require(OleSetClipboard(data.ptr), "Shell to clipboard");
    QCoreApplication::processEvents();
}
void checkFileObject(IDataObject *object, const QStringList &paths) {
    FORMATETC fmt{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    require(object->GetData(&fmt, &medium), "CF_HDROP");
    auto drop = HDROP(medium.hGlobal);
    const UINT n = DragQueryFileW(drop, 0xffffffffu, nullptr, 0);
    check(n == UINT(paths.size()), "file count");
    for (UINT i = 0; i < n; ++i) {
        std::vector<wchar_t> name(32768);
        check(DragQueryFileW(drop, i, name.data(), UINT(name.size())) != 0, "Shell path");
        check(QDir::fromNativeSeparators(QString::fromWCharArray(name.data())) == paths[int(i)],
              "clipboard order");
    }
    ReleaseStgMedium(&medium);
    fmt.cfFormat = CLIPFORMAT(RegisterClipboardFormatW(L"Preferred DropEffect"));
    require(object->GetData(&fmt, &medium), "Preferred DropEffect");
    const auto *effect = static_cast<DWORD *>(GlobalLock(medium.hGlobal));
    check(effect && *effect == DROPEFFECT_COPY, "clipboard is not copy-only");
    GlobalUnlock(medium.hGlobal);
    ReleaseStgMedium(&medium);
}
void shellFolder(IDataObject *object, const QString &folder, bool commit) {
    Ref<IShellItem> dest;
    require(SHCreateItemFromParsingName(WinFiles::wide(QDir::toNativeSeparators(folder)), nullptr,
                                        IID_PPV_ARGS(&dest.ptr)),
            "destination Shell item");
    Ref<IDropTarget> target;
    require(dest->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&target.ptr)), "Shell IDropTarget");
    DWORD effect = DROPEFFECT_COPY;
    POINTL point{12, 12};
    require(target->DragEnter(object, MK_LBUTTON | MK_CONTROL, point, &effect), "Shell drag enter");
    check((effect & DROPEFFECT_COPY) != 0, "Shell rejected copy");
    if (!commit) {
        require(target->DragLeave(), "Shell cancel drag");
        return;
    }
    effect = DROPEFFECT_COPY;
    require(target->Drop(object, MK_CONTROL, point, &effect), "Shell copy drop");
    check(effect == DROPEFFECT_COPY, "Shell did not report copy");
}
} // namespace
