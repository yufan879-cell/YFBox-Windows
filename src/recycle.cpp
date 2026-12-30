#include "winfiles.h"
#ifdef Q_OS_WIN
#include <shellapi.h>
#include <shlobj.h>
#include <QDir>
#include <QFileInfo>
#include <QUuid>

namespace WinFiles {
bool mayRecycle(DWORD flags) {
    return (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) != 0;
}

namespace {
bool sameFile(const QString &path, const QString &expected, unsigned links) {
    Handle file(CreateFileW(wide(nativePath(path)), FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    return file && inspect(file.get(), info) && info.nNumberOfLinks == links && identity(info) == expected &&
           matchesPath(file.get(), path);
}

// Never consent to the Shell converting a recycle operation to a permanent delete.
// A short-lived second hard link also keeps the bytes alive until PostDeleteItem.
class RecycleGuard final : public IFileOperationProgressSink {
  public:
    RecycleGuard(QString p, QString id) : path(std::move(p)), expected(std::move(id)) {}
    bool recycled = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **p) override {
        if (!p)
            return E_POINTER;
        *p = nullptr;
        if (iid != IID_IUnknown && iid != IID_IFileOperationProgressSink)
            return E_NOINTERFACE;
        *p = static_cast<IFileOperationProgressSink *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto left = InterlockedDecrement(&refs);
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem *entry) override {
        if (!mayRecycle(flags) || !entry)
            return E_ABORT;
        PWSTR display = nullptr;
        if (FAILED(entry->GetDisplayName(SIGDN_FILESYSPATH, &display)) || !display)
            return E_ABORT;
        const auto actual = QDir::fromNativeSeparators(QString::fromWCharArray(display));
        CoTaskMemFree(display);
        return actual.compare(path, Qt::CaseInsensitive) == 0 && sameFile(path, expected, 2) ? S_OK : E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem *, HRESULT hr, IShellItem *created) override {
        recycled = SUCCEEDED(hr) && created != nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem *, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override {
        return E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT,
                                           IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override {
        return E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT,
                                           IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem *, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem *, LPCWSTR, LPCWSTR, DWORD, HRESULT,
                                          IShellItem *) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }

  private:
    LONG refs = 1;
    const QString path, expected;
};
} // namespace

bool recycle(const QString &path, const QString &expected) {
    const auto parent = QFileInfo(path).absolutePath();
    if (!ordinaryFolder(parent) || !sameFile(path, expected, 1))
        return false;
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized))
        return false;
    auto *guard = new RecycleGuard(path, expected);
    IFileOperation *operation = nullptr;
    IShellItem *item = nullptr;
    const auto backup = QDir(parent).filePath(".recycle-" + QUuid::createUuid().toString(QUuid::Id128));
    bool linked = false;
    const auto flags = FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_NORECURSION |
                       FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE | FOFX_NOCOPYHOOKS;
    BOOL aborted = TRUE;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(&operation))) &&
              SUCCEEDED(operation->SetOperationFlags(flags)) &&
              SUCCEEDED(SHCreateItemFromParsingName(wide(QDir::toNativeSeparators(path)), nullptr,
                                                    IID_PPV_ARGS(&item))) &&
              SUCCEEDED(operation->DeleteItem(item, guard)) &&
              (linked = CreateHardLinkW(wide(nativePath(backup)), wide(nativePath(path)), nullptr)) &&
              SUCCEEDED(operation->PerformOperations()) &&
              SUCCEEDED(operation->GetAnyOperationsAborted(&aborted)) && !aborted && guard->recycled;
    if (item)
        item->Release();
    if (operation)
        operation->Release();
    guard->Release();
    CoUninitialize();
    if (!linked)
        return false;
    // Only release our recovery link if a second link still exists. A failed or
    // unavailable recycle bin never gets a permanent-delete fallback.
    if (sameFile(backup, expected, 2) && (ok || sameFile(path, expected, 2))) {
        if (!DeleteFileW(wide(nativePath(backup))))
            return false;
        return ok && !QFileInfo::exists(path);
    }
    if (sameFile(backup, expected, 1))
        MoveFileW(wide(nativePath(backup)), wide(nativePath(path)));
    return false;
}
} // namespace WinFiles
#endif
