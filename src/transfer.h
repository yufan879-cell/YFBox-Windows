#pragma once
#include <QImage>
#include <QMimeData>
#include <memory>
#include <vector>
#ifdef Q_OS_WIN
#include "winfiles.h"
#endif

namespace Transfer {
enum class Content { Files, Streams, Image, Unavailable };
Content classify(const QMimeData *data);
QStringList paths(const QMimeData *data);
bool resemblesCard(const QMimeData *data);
QImage image(const QMimeData *data);
QMimeData *outgoing(const QStringList &paths);
QString help();
struct Lease {
#ifdef Q_OS_WIN
    std::vector<WinFiles::Handle> handles;
#endif
};
std::shared_ptr<Lease> hold(const QStringList &sources);
} // namespace Transfer
