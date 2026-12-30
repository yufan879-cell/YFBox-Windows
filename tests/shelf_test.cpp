#include "../src/shelf.h"
#include <QCoreApplication>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

namespace {
int count = 0;
void verify(bool ok, const char *msg) {
    if (!ok)
        throw std::runtime_error(msg);
    ++count;
}
template <class F> void rejects(F operation) {
    try {
        operation();
    } catch (const std::runtime_error &) {
        ++count;
        return;
    }
    throw std::runtime_error("expected failure");
}
void writeFile(const QString &path, const QByteArray &data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        throw std::runtime_error("fixture write");
}
QByteArray readFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw std::runtime_error("fixture read");
    return f.readAll();
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir temp;
        verify(temp.isValid(), "scratch dir");
        const auto root = temp.filePath("中转 站");
        const auto original = temp.filePath("试卷 01.txt");
        writeFile(original, "first");
        {
            const auto dir = temp.filePath("reference-test");
            Shelf personal(dir);
            personal.load();
            const auto ref = personal.addFile(original, "ref", "reference");
            const auto chat = personal.addFile(original, "files", "wechat");
            const auto clip = personal.addFile(original, "files", "copy");
            verify(chat.path != original && ref.path == original && ref.reference(), "ownership separation");
            verify(QFileInfo(chat.path).fileName() == QFileInfo(original).fileName(), "no name collision");
            rejects([&] { personal.addFile(chat.path, "bad", "reference"); });
            personal.mark({chat.id}, Shelf::Starred, true);
            personal.mark({clip.id}, Shelf::Pinned, true);
            personal.mark({ref.id, chat.id}, Shelf::History, true);
            Shelf after(dir);
            after.load();
            verify(after.items()[0].history && after.items()[1].starred && after.items()[2].pinned, "flags");
            rejects([&] { after.trash(chat.id); });
            rejects([&] { after.trash(clip.id); });
            const auto later = QDateTime::currentMSecsSinceEpoch() + 170LL * 3600000;
            verify(after.expired(later, 1).isEmpty(), "protected and external never expire");
            after.mark({chat.id}, Shelf::Starred, false);
            after.mark({clip.id}, Shelf::Pinned, false);
            after.mark({clip.id}, Shelf::Shared, true);
            verify(after.expired(later, 168) == QStringList{chat.id} && after.expired(later, 0).isEmpty(),
                   "manual default and clipboard protection");
            after.trash(ref.id);
            verify(readFile(original) == "first" && after.items().size() == 2, "never recycle originals");
            const auto r2 = after.addFile(original, "ref", "reference");
            writeFile(original, "changed original");
            rejects([&] { after.paths({r2.id}); });
            after.trash(r2.id);
            verify(readFile(original) == "changed original", "changed external untouched");
            writeFile(original, "first");
            const auto idx = QDir(dir).filePath("index.json");
            auto object = QJsonDocument::fromJson(readFile(idx)).object();
            auto items = object["items"].toArray();
            auto first = items.first().toObject();
            first["source"] = original;
            items[0] = first;
            object["items"] = items;
            writeFile(idx, QJsonDocument(object).toJson());
            rejects([&] { after.load(); });
        }
        Shelf shelf(root);
        shelf.load();
        const auto a = shelf.addFile(original, "batch-1");
        writeFile(original, "second");
        const auto b = shelf.addFile(original, "batch-2", "result");
        verify(a.path != original && a.path != b.path && a.bytes == 5 && a.kind == "copy", "snapshot");
        verify(readFile(a.path) == "first" && readFile(b.path) == "second" && b.kind == "result", "unique");
        verify(QFileInfo(b.path).fileName() == "试卷 01 (2).txt", "numbering");
        QImage image(10, 20, QImage::Format_ARGB32);
        image.fill(Qt::blue);
        const auto c = shelf.addImage(image, "batch-2");
        verify(c.kind == "shot" && QImage(c.path).size() == image.size(), "png");
        verify(shelf.paths({c.id, a.id}) == QStringList{c.path, a.path}, "selection order");
        rejects([&] { shelf.paths({a.id, "unknown"}); });
        rejects([&] { shelf.reorder({a.id, b.id}); });
        rejects([&] { shelf.reorder({b.id, b.id, c.id}); });
        rejects([&] { shelf.addFile(temp.path(), "batch-1"); });
        rejects([&] { shelf.addFile(original, "batch-1", "unknown"); });
        rejects([&] { shelf.addImage({}, "batch-1"); });
        rejects([&] { shelf.trash("unknown"); });
        shelf.reorder({c.id, a.id, b.id});
        Shelf reload(root);
        reload.load();
        verify(reload.items().size() == 3 && reload.items().first().id == c.id &&
                   reload.items().last().batch == "batch-2",
               "atomic persistence");
        verify(reload.paths({a.id, b.id}) == QStringList{a.path, b.path}, "reload paths");
        // Never ask the host to recycle any real file. Work with isolated fixtures only.
        verify(QFile::remove(a.path), "simulate missing copy");
        rejects([&] { reload.paths({c.id, a.id, b.id}); });
        rejects([&] { reload.trash(a.id); });
        rejects([&] { reload.forgetMissing(b.id); });
        const auto staleIndex = readFile(QDir(root).filePath("index.json"));
        reload.forgetMissing(a.id);
        verify(reload.items().size() == 2 && readFile(original) == "second", "remove only stale row");
        writeFile(QDir(root).filePath("index.json"), staleIndex);
        reload.load();
        writeFile(b.path, "changed and longer");
        rejects([&] { reload.paths({b.id}); });
        verify(readFile(original) == "second", "source untouched");
        const auto index = QDir(root).filePath("index.json");
        const auto raw = readFile(index);
        verify(!raw.contains(original.toUtf8()), "no source path stored");
        for (const QString &name : QStringList{"../../outside", "..\\outside", "C:bad", "NUL.txt", original}) {
            auto obj = QJsonDocument::fromJson(raw).object();
            auto entries = obj.value("items").toArray();
            auto record = entries.at(0).toObject();
            record["name"] = name;
            entries[0] = record;
            obj["items"] = entries;
            writeFile(index, QJsonDocument(obj).toJson());
            rejects([&] { reload.load(); });
            rejects([&] { reload.addFile(original, "blocked"); });
        }
        writeFile(index, "{bad json");
        rejects([&] { reload.load(); });
        verify(readFile(index) == "{bad json" && readFile(original) == "second", "invalid index preserved");
#ifndef Q_OS_WIN
        writeFile(index, raw);
        verify(QFile::link(original, a.path), "link fixture");
        rejects([&] { reload.load(); });
        verify(readFile(original) == "second", "link target preserved");
#endif
        std::cout << "Shelf OK: " << count << " checks\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Shelf failed: " << e.what() << '\n';
        return 1;
    }
}
