// One-shot accessibility client. Runs only after a qualifying, opt-in drop.
// Reads a private stdin ticket. No text, filenames or diagnostics go to stdout.
#include "chatassist.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <ole2.h>
#include <initguid.h>
#include <uiautomation.h>
#include <memory>
#include <vector>
#include <stdexcept>

namespace {
using namespace ChatAssist;
template <class T> class Ref {
    T *value = nullptr;

  public:
    Ref() = default;
    Ref(const Ref &) = delete;
    Ref(Ref &&from) noexcept : value(std::exchange(from.value, nullptr)) {}
    Ref &operator=(Ref &&from) noexcept {
        if (this != &from) {
            if (value)
                value->Release();
            value = std::exchange(from.value, nullptr);
        }
        return *this;
    }
    ~Ref() {
        if (value)
            value->Release();
    }
    T *get() const { return value; }
    T *operator->() const { return value; }
    T **out() { return &value; }
    explicit operator bool() const { return value != nullptr; }
};
using Node = Ref<IUIAutomationElement>;
void demand(bool ok) {
    if (!ok)
        throw std::runtime_error("no unique target");
}
void ok(HRESULT hr) {
    demand(hr == S_OK);
}
QRect visible(IUIAutomationElement *node, DWORD pid) {
    int owner = 0;
    BOOL hidden = TRUE, enabled = FALSE;
    RECT rc{};
    ok(node->get_CurrentProcessId(&owner));
    demand(DWORD(owner) == pid);
    ok(node->get_CurrentIsOffscreen(&hidden));
    ok(node->get_CurrentIsEnabled(&enabled));
    ok(node->get_CurrentBoundingRectangle(&rc));
    demand(!hidden && enabled && rc.bottom > rc.top && rc.right > rc.left);
    return QRect(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top);
}
bool same(IUIAutomation *uia, IUIAutomationElement *a, IUIAutomationElement *b) {
    BOOL match = FALSE;
    ok(uia->CompareElements(a, b, &match));
    return match;
}
bool matches(IUIAutomationElement *e, const QString &name, bool button) {
    BSTR text = nullptr;
    ok(e->get_CurrentName(&text));
    const auto actual =
        SysStringLen(text) <= 256 && text ? QString::fromWCharArray(text, SysStringLen(text)) : QString();
    SysFreeString(text);
    return button ? actual == "下载" || actual == "Download" : actual == name;
}
Node findButton(IUIAutomation *uia, const Ticket &t, const QString &name) {
    Node hit;
    ok(uia->ElementFromPoint(t.origin, hit.out()));
    demand(bool(hit));
    const QPoint point(t.origin.x, t.origin.y);
    demand(visible(hit.get(), t.pid).contains(point));
    Ref<IUIAutomationTreeWalker> walker;
    ok(uia->get_ControlViewWalker(walker.out()));
    demand(bool(walker));
    auto *cursor = hit.get();
    std::vector<Node> ancestors;
    for (int depth = 0; depth < 4; ++depth) {
        const auto frame = visible(cursor, t.pid);
        // Never search a window, conversation list, edit field or the entire desktop.
        demand(frame.width() <= 1150 && frame.height() <= 420 && frame.contains(point));
        CONTROLTYPEID type = 0;
        ok(cursor->get_CurrentControlType(&type));
        if (type == UIA_GroupControlTypeId || type == UIA_ListItemControlTypeId ||
            type == UIA_PaneControlTypeId || type == UIA_CustomControlTypeId) {
            std::vector<Node> candidates;
            QList<Part> parts;
            Node child;
            ok(walker->GetFirstChildElement(cursor, child.out()));
            while (child) {
                demand(parts.size() < 20);
                const auto rect = visible(child.get(), t.pid);
                demand(frame.contains(rect));
                CONTROLTYPEID kind = 0;
                ok(child->get_CurrentControlType(&kind));
                if (kind == UIA_TextControlTypeId || kind == UIA_ButtonControlTypeId) {
                    const bool button = kind == UIA_ButtonControlTypeId;
                    const bool match = matches(child.get(), name, button);
                    parts.append(
                        Part{button ? (match ? Part::Download : Part::OtherButton) : Part::Label, rect, match});
                    candidates.emplace_back(std::move(child));
                } else {
                    demand(kind == UIA_ImageControlTypeId);
                    parts.append(Part{Part::Label, rect, false});
                    candidates.emplace_back(std::move(child));
                }
                Node next;
                ok(walker->GetNextSiblingElement(candidates.back().get(), next.out()));
                child = std::move(next);
            }
            const int index = choose(name, point, frame, parts);
            demand(index >= 0);
            auto &target = candidates.at(size_t(index));
            const auto center = parts.at(index).rect.center();
            POINT location{center.x(), center.y()};
            demand(GetAncestor(WindowFromPoint(location), GA_ROOT) == t.top);
            Node front;
            ok(uia->ElementFromPoint(location, front.out()));
            demand(front && same(uia, target.get(), front.get()));
            return std::move(target);
        }
        demand(type == UIA_TextControlTypeId || type == UIA_ImageControlTypeId ||
               type == UIA_ButtonControlTypeId);
        Node parent;
        ok(walker->GetParentElement(cursor, parent.out()));
        demand(bool(parent));
        cursor = parent.get();
        ancestors.emplace_back(std::move(parent));
    }
    throw std::runtime_error("not a file card");
}
bool ready(const Ticket &ticket, const QString &path) {
    return ticket.current(GetTickCount64()) && ticket.foreground() && eligible(path);
}
int invokeOnce() {
    Ticket t;
    QString path;
    auto input = GetStdHandle(STD_INPUT_HANDLE);
    if (!input || GetFileType(input) != FILE_TYPE_PIPE)
        return 2;
    QByteArray bytes;
    char buffer[8193];
    DWORD n = 0;
    while (ReadFile(input, buffer, sizeof(buffer), &n, nullptr) && n) {
        bytes.append(buffer, n);
        if (bytes.size() > 8192)
            return 2;
    }
    if (!decode(bytes, t, path) || !ready(t, path))
        return 2;
    const auto exe = processFile(t.pid);
    if (!trustedClient(exe))
        return 3;
    const auto name = QFileInfo(path).fileName();
    Ref<IUIAutomation> uia;
    ok(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation,
                        reinterpret_cast<void **>(uia.out())));
    demand(bool(uia) && ready(t, path));
    auto first = findButton(uia.get(), t, name);
    auto second = findButton(uia.get(), t, name);
    demand(first && second && same(uia.get(), first.get(), second.get()));
    Ref<IUIAutomationInvokePattern> press;
    ok(second->GetCurrentPatternAs(UIA_InvokePatternId, IID_IUIAutomationInvokePattern,
                                   reinterpret_cast<void **>(press.out())));
    demand(press && processFile(t.pid) == exe && ready(t, path));
    ok(press->Invoke()); // never synthesize keyboard events or click coordinates
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 1 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 1;
    int result = 4;
    try {
        result = invokeOnce();
    } catch (...) {
    }
    CoUninitialize();
    return result;
}
