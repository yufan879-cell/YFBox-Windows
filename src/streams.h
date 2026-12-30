#pragma once
#include <QMimeData>
#include <QTemporaryDir>
#include <QStringList>
#include <memory>
#ifdef Q_OS_WIN
struct IDataObject;
namespace Streams {
struct Batch {
    QTemporaryDir folder;
    QStringList files;
    QString error;
};
using Packet = std::shared_ptr<Batch>;
class Reader {
  public:
    Reader();
    ~Reader();
    Reader(const Reader &) = delete;
    Reader &operator=(const Reader &) = delete;

  private:
    class Native;
    Native *native = nullptr;
};
bool offered(const QMimeData *data);
Packet read(const QMimeData *data);
Packet extract(IDataObject *object);
} // namespace Streams
#endif
