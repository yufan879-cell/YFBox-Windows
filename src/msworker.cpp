// Optional Microsoft Office backend. The main app launches this hidden helper
// in a fresh job directory and only passes a fixed extension, never a command.
#include "winfiles.h"
#include "winoffice.h"
#include <objbase.h>
#include <oleauto.h>
#include <tlhelp32.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <vector>
#include <stdexcept>
#include <cstdio>

namespace {
using namespace WinFiles;
bool running(const QString &name) {
    Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    if (!snap || !Process32FirstW(snap.get(), &p))
        return true;
    do {
        if (QString::fromWCharArray(p.szExeFile).compare(name, Qt::CaseInsensitive) == 0)
            return true;
    } while (Process32NextW(snap.get(), &p));
    return GetLastError() != ERROR_NO_MORE_FILES;
}

void checked(HRESULT value) {
    if (FAILED(value)) {
        std::fprintf(stderr, "Office automation call failed (HRESULT 0x%08lx)\n",
                     static_cast<unsigned long>(value));
        throw std::runtime_error("Office COM call failed");
    }
}

class Value {
  public:
    VARIANT v;
    Value() { VariantInit(&v); }
    explicit Value(int n) : Value() {
        v.vt = VT_I4;
        v.lVal = n;
    }
    explicit Value(bool b) : Value() {
        v.vt = VT_BOOL;
        v.boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
    }
    explicit Value(const QString &s) : Value() {
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocStringLen(wide(s), UINT(s.size()));
        if (!v.bstrVal)
            throw std::bad_alloc();
    }
    Value(const Value &) = delete;
    Value &operator=(const Value &) = delete;
    Value(Value &&other) noexcept : v(other.v) { VariantInit(&other.v); }
    Value &operator=(Value &&other) noexcept {
        if (this != &other) {
            VariantClear(&v);
            v = other.v;
            VariantInit(&other.v);
        }
        return *this;
    }
    ~Value() { VariantClear(&v); }
    static Value missing() {
        Value x;
        x.v.vt = VT_ERROR;
        x.v.scode = DISP_E_PARAMNOTFOUND;
        return x;
    }
    static Value start(const wchar_t *prog) {
        CLSID clsid{};
        checked(CLSIDFromProgID(prog, &clsid));
        Value x;
        x.v.vt = VT_DISPATCH;
        checked(CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_IDispatch,
                                 reinterpret_cast<void **>(&x.v.pdispVal)));
        return x;
    }
    bool object() const { return v.vt == VT_DISPATCH && v.pdispVal; }
    int integer() const {
        if (v.vt == VT_I4)
            return v.lVal;
        if (v.vt == VT_I2)
            return v.iVal;
        throw std::runtime_error("Office did not return a count");
    }
    Value call(const wchar_t *name, WORD flags = DISPATCH_PROPERTYGET,
               std::initializer_list<Value> args = {}) const {
        if (!object())
            throw std::runtime_error("Office object unavailable");
        auto method = const_cast<LPOLESTR>(name);
        DISPID id{};
        const auto lookup = v.pdispVal->GetIDsOfNames(IID_NULL, &method, 1, LOCALE_USER_DEFAULT, &id);
        if (FAILED(lookup))
            std::fprintf(stderr, "Property lookup: %ls\n", name);
        checked(lookup);
        // Arguments in DISPPARAMS are in reverse order. The Value owners live
        // throughout Invoke. The temporary VARIANT array only borrows them.
        std::vector<VARIANT> values;
        for (const auto &arg : args)
            values.push_back(arg.v);
        std::reverse(values.begin(), values.end());
        DISPID put = DISPID_PROPERTYPUT;
        DISPPARAMS params{values.data(), flags == DISPATCH_PROPERTYPUT ? &put : nullptr, UINT(values.size()),
                          flags == DISPATCH_PROPERTYPUT ? 1u : 0u};
        Value result;
        EXCEPINFO error{};
        UINT paramError{};
        auto hr = v.pdispVal->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &params, &result.v, &error,
                                     &paramError);
        SysFreeString(error.bstrDescription);
        SysFreeString(error.bstrSource);
        SysFreeString(error.bstrHelpFile);
        if (FAILED(hr))
            std::fprintf(stderr, "Method: %ls, flags: %u, arg: %u\n", name, unsigned(flags), paramError);
        checked(hr);
        return result;
    }
    void set(const wchar_t *key, Value value) const { call(key, DISPATCH_PROPERTYPUT, {std::move(value)}); }
};

int convert(const QString &ext) {
    const bool word = ext == "docx";
    const bool excel = ext == "xlsx";
    if (!word && !excel && ext != "pptx")
        return 24;
    const auto path = QDir::current().filePath("input." + ext);
    const auto pdf = QDir::current().filePath("input.pdf");
    const auto native = QDir::toNativeSeparators(path);
    const auto destination = QDir::toNativeSeparators(pdf);
    if (!ordinaryFolder(QDir::currentPath()) || !QFileInfo(path).isFile() || QFileInfo(path).isSymLink() ||
        QFileInfo::exists(pdf))
        return 24;
    WinOffice::inspectPackage(path);
    if (running(word ? "winword.exe" : excel ? "excel.exe" : "powerpnt.exe"))
        return 20;
    const auto collectionName = word ? L"Documents" : excel ? L"Workbooks" : L"Presentations";
    Value app, collection, document, security, alerts;
    int phase = 21;
    bool owned = false;
    try {
        app = Value::start(word    ? L"Word.Application"
                           : excel ? L"Excel.Application"
                                   : L"PowerPoint.Application");
        collection = app.call(collectionName);
        if (collection.call(L"Count").integer() != 0)
            return 20;
        owned = true;
        security = app.call(L"AutomationSecurity");
        alerts = app.call(L"DisplayAlerts");
        app.set(L"AutomationSecurity", Value(3)); // msoAutomationSecurityForceDisable
        if (excel)
            app.set(L"DisplayAlerts", Value(false));
        else
            app.set(L"DisplayAlerts", Value(word ? 0 : 1));
        phase = 22;
        if (word) {
            document = collection.call(L"Open", DISPATCH_METHOD,
                                       {Value(native), Value(false), Value(true), Value(false),
                                        Value::missing(), Value::missing(), Value::missing(), Value::missing(),
                                        Value::missing(), Value::missing(), Value::missing(), Value(false)});
        } else if (excel) {
            document =
                collection.call(L"Open", DISPATCH_METHOD,
                                {Value(native), Value(0), Value(true), Value::missing(), Value::missing(),
                                 Value::missing(), Value(true), Value::missing(), Value::missing(),
                                 Value::missing(), Value(false), Value::missing(), Value(false)});
        } else {
            document =
                collection.call(L"Open", DISPATCH_METHOD, {Value(native), Value(-1), Value(0), Value(0)});
        }
        if (!document.object())
            throw std::runtime_error("protected or unreadable");
        phase = 23;
        if (word)
            document.call(L"ExportAsFixedFormat", DISPATCH_METHOD,
                          {Value(destination), Value(17), Value(false)});
        else if (excel)
            document.call(L"ExportAsFixedFormat", DISPATCH_METHOD, {Value(0), Value(destination)});
        else
            document.call(L"SaveAs", DISPATCH_METHOD, {Value(destination), Value(32)});
        if (QFileInfo(pdf).size() > 32)
            phase = 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Stage %d: %s\n", phase, e.what());
    }
    // Only close our own temporary document. Never enumerate a user's documents,
    // close another session or kill an Office process by name.
    if (document.object()) {
        try {
            if (word)
                document.call(L"Close", DISPATCH_METHOD, {Value(0)});
            else if (excel)
                document.call(L"Close", DISPATCH_METHOD, {Value(false)});
            else
                document.call(L"Close", DISPATCH_METHOD);
        } catch (...) {
        }
    }
    if (owned) {
        try {
            if (security.v.vt != VT_EMPTY)
                app.set(L"AutomationSecurity", std::move(security));
        } catch (...) {
        }
        try {
            if (alerts.v.vt != VT_EMPTY)
                app.set(L"DisplayAlerts", std::move(alerts));
        } catch (...) {
        }
        try {
            if (collection.call(L"Count").integer() == 0)
                app.call(L"Quit", DISPATCH_METHOD);
        } catch (...) {
        }
    }
    return phase;
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().size() != 3 || app.arguments().at(1) != "--export-pdf")
        return 24;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 21;
    int result = 24;
    try {
        result = convert(app.arguments().at(2));
    } catch (...) {
    }
    CoUninitialize();
    return result;
}
