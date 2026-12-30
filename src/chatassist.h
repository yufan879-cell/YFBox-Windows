#pragma once
#include <QtGlobal>
#ifdef Q_OS_WIN
#include "winfiles.h"
#include <QRect>
#include <QList>
#include <QStringList>

namespace ChatAssist {
struct Ticket {
    HWND top = nullptr;
    DWORD pid = 0;
    POINT origin{};
    quint64 start = 0, release = 0;
    bool current(quint64 now) const;
    bool foreground() const;
};
class Capture {
  public:
    Capture() = default;
    Capture(const Capture &) = delete;
    Capture &operator=(const Capture &) = delete;
    ~Capture();
    bool enable(bool enabled);
    bool active() const { return hook != nullptr; }
    Ticket consume();

  private:
    HWINEVENTHOOK hook = nullptr;
    Ticket last;
    static void CALLBACK observe(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
};
bool trustedClient(const QString &exe);
bool eligible(const QString &path);
QString processFile(DWORD pid);
QByteArray request(const Ticket &t, const QString &path);
bool decode(QByteArray bytes, Ticket &t, QString &path);

struct Part {
    enum Kind { Label, Download, OtherButton } kind;
    QRect rect;
    bool matches = false;
};
// Return an index only for one intact card and an exact visible name.
int choose(const QString &name, QPoint origin, QRect card, const QList<Part> &parts);
} // namespace ChatAssist
#endif
