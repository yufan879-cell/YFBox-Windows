#include "chatassist.h"
#ifdef Q_OS_WIN
#include "shelf.h"
#include "inbox.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QIODevice>

namespace ChatAssist {
namespace {
Capture *instance = nullptr;
bool clientName(const QString &path) {
    const auto name = QFileInfo(path).fileName();
    return name.compare("WeChat.exe", Qt::CaseInsensitive) == 0 ||
           name.compare("Weixin.exe", Qt::CaseInsensitive) == 0;
}
bool onClient(HWND target, POINT p) {
    return target && GetAncestor(WindowFromPoint(p), GA_ROOT) == target && GetForegroundWindow() == target &&
           IsWindowVisible(target) && !IsIconic(target);
}
} // namespace
QString processFile(DWORD pid) {
    WinFiles::Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    wchar_t buffer[32768]{};
    DWORD n = DWORD(std::size(buffer));
    if (!process || !QueryFullProcessImageNameW(process.get(), 0, buffer, &n))
        return {};
    return QDir::fromNativeSeparators(QString::fromWCharArray(buffer, n));
}
bool trustedClient(const QString &exe) {
    return clientName(exe) && WinFiles::localDrive(exe) &&
           WinFiles::ordinaryFolder(QFileInfo(exe).absolutePath()) && !QFileInfo(exe).isSymLink() &&
           WinFiles::verifiedPublisher(exe) == "Tencent Technology (Shenzhen) Company Limited";
}
bool Ticket::current(quint64 now) const {
    return top && pid && start && release >= start && release - start <= 15000 && now >= release &&
           now - release <= 3500;
}
bool Ticket::foreground() const {
    DWORD active = 0;
    return top && pid && GetWindowThreadProcessId(top, &active) && active == pid && onClient(top, origin);
}
Capture::~Capture() {
    enable(false);
}
bool Capture::enable(bool enabled) {
    if (!enabled) {
        if (hook)
            UnhookWinEvent(hook);
        if (instance == this)
            instance = nullptr;
        hook = nullptr;
        last = {};
        return true;
    }
    if (hook)
        return true;
    if (instance)
        return false;
    // Only MSAA drag start/end notifications. No global keyboard, mouse, text or screen capture.
    hook = SetWinEventHook(EVENT_SYSTEM_DRAGDROPSTART, EVENT_SYSTEM_DRAGDROPEND, nullptr, observe, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (hook)
        instance = this;
    return hook != nullptr;
}
void CALLBACK Capture::observe(HWINEVENTHOOK handle, DWORD event, HWND hwnd, LONG, LONG, DWORD, DWORD tick) {
    auto *self = instance;
    if (!self || handle != self->hook)
        return;
    self->last = {};
    if (event != EVENT_SYSTEM_DRAGDROPSTART || !hwnd || DWORD(GetTickCount() - tick) > 160 ||
        !(GetAsyncKeyState(VK_LBUTTON) & 0x8000))
        return;
    Ticket ticket;
    ticket.top = GetAncestor(hwnd, GA_ROOT);
    if (!ticket.top || ticket.top != GetForegroundWindow() ||
        !GetWindowThreadProcessId(ticket.top, &ticket.pid) || !clientName(processFile(ticket.pid)) ||
        !GetCursorPos(&ticket.origin) || !ticket.foreground())
        return;
    ticket.start = GetTickCount64();
    self->last = ticket;
}
Ticket Capture::consume() {
    auto t = last;
    last = {};
    t.release = GetTickCount64();
    if (!hook || !t.current(t.release) || !t.foreground())
        return {};
    return t;
}
bool eligible(const QString &path) {
    const auto f = QFileInfo(path);
    static const QRegularExpression known(
        R"((?:/xwechat_files/[^/]+/msg/file|/WeChat Files/[^/]+/FileStorage/File)/(?:\d{4}-\d{2}/)?[^/]+$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto category = Inbox::category(path);
    if (!known.match(path).hasMatch() || !WinFiles::localDrive(path) ||
        !WinFiles::ordinaryFolder(f.absolutePath()) || !Shelf::validName(f.fileName()) ||
        !QStringList{"图片", "视频", "音频", "文档", "PDF", "压缩包"}.contains(category))
        return false;
    // Never invoke for an existing object (even a zero-length or locked one).
    return GetFileAttributesW(WinFiles::wide(WinFiles::nativePath(path))) == INVALID_FILE_ATTRIBUTES &&
           GetLastError() == ERROR_FILE_NOT_FOUND;
}
QByteArray request(const Ticket &t, const QString &path) {
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out << quint32(0x59465731) << quint64(quintptr(t.top)) << quint32(t.pid) << qint32(t.origin.x)
        << qint32(t.origin.y) << t.start << t.release << path;
    return bytes;
}
bool decode(QByteArray bytes, Ticket &t, QString &path) {
    if (bytes.size() > 8192 || bytes.size() < 44)
        return false;
    QDataStream in(bytes);
    quint32 magic = 0, pid = 0;
    quint64 handle = 0;
    qint32 x = 0, y = 0;
    in >> magic >> handle >> pid >> x >> y >> t.start >> t.release;
    if (magic != 0x59465731)
        return false;
    quint32 size = 0;
    in >> size;
    if (!size || size > 8000 || size % 2 || in.device()->bytesAvailable() != size)
        return false;
    in.device()->seek(in.device()->pos() - 4);
    in >> path;
    t.top = HWND(quintptr(handle));
    t.pid = pid;
    t.origin = {x, y};
    return in.status() == QDataStream::Ok && in.atEnd() && !path.isEmpty();
}
int choose(const QString &name, QPoint origin, QRect card, const QList<Part> &parts) {
    if (!Shelf::validName(name) || !card.contains(origin) || card.width() < 80 || card.width() > 1150 ||
        card.height() < 28 || card.height() > 420 || parts.isEmpty() || parts.size() > 20)
        return -1;
    int exact = 0, button = -1;
    for (int i = 0; i < parts.size(); ++i) {
        const auto &part = parts.at(i);
        if (!card.contains(part.rect) || part.rect.isEmpty())
            return -1;
        if (part.kind == Part::Label)
            exact += part.matches ? 1 : 0;
        else if (part.kind == Part::Download && button < 0 && part.rect.width() <= 190 &&
                 part.rect.height() <= 160 && part.matches)
            button = i;
        else
            return -1; // Never guess between buttons or choose an unfamiliar control.
    }
    return exact == 1 ? button : -1;
}
} // namespace ChatAssist
#endif
