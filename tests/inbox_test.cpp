#include "native_helpers.h"
#include "edge.h"
#include "streams.h"
#include "inbox.h"
#include <shlwapi.h>
#include <atomic>
#include <iostream>

namespace {
CLIPFORMAT descriptor() {
    return CLIPFORMAT(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
}
CLIPFORMAT contents() {
    return CLIPFORMAT(RegisterClipboardFormatW(CFSTR_FILECONTENTS));
}
struct Source : public IDataObject {
    ULONG refs = 1;
    int reads = 0;
    QList<QPair<QString, QByteArray>> items;
    int adjustment = 0;
    bool failSecond = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, IID_IDataObject)) {
            *out = static_cast<IDataObject *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *f) override {
        if (!f || f->dwAspect != DVASPECT_CONTENT)
            return DV_E_FORMATETC;
        if (f->cfFormat == descriptor() && f->tymed & TYMED_HGLOBAL && f->lindex == -1)
            return S_OK;
        if (f->cfFormat == contents() && f->lindex >= 0 && f->lindex < items.size() &&
            f->tymed & (f->lindex == 0 ? TYMED_ISTREAM : TYMED_HGLOBAL))
            return S_OK;
        return DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *f, STGMEDIUM *out) override {
        if (!out || FAILED(QueryGetData(f)))
            return DV_E_FORMATETC;
        *out = {};
        if (f->cfFormat == descriptor()) {
            const auto n = sizeof(UINT) + sizeof(FILEDESCRIPTORW) * items.size();
            out->tymed = TYMED_HGLOBAL;
            out->hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n);
            auto *p = static_cast<FILEGROUPDESCRIPTORW *>(GlobalLock(out->hGlobal));
            if (!p)
                return E_OUTOFMEMORY;
            p->cItems = UINT(items.size());
            for (int i = 0; i < items.size(); ++i) {
                auto &d = p->fgd[i];
                d.dwFlags = FD_FILESIZE | FD_ATTRIBUTES;
                d.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
                d.nFileSizeLow = DWORD(items.at(i).second.size() + adjustment);
                const auto name = items.at(i).first.toStdWString();
                wcsncpy(d.cFileName, name.c_str(), MAX_PATH - 1);
            }
            GlobalUnlock(out->hGlobal);
            return S_OK;
        }
        ++reads;
        const auto &bytes = items.at(f->lindex).second;
        if (f->lindex == 0) {
            out->tymed = TYMED_ISTREAM;
            if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &out->pstm)))
                return E_OUTOFMEMORY;
            ULONG n = 0;
            if (FAILED(out->pstm->Write(bytes.data(), ULONG(bytes.size()), &n)))
                return E_FAIL;
            LARGE_INTEGER zero{};
            return out->pstm->Seek(zero, STREAM_SEEK_SET, nullptr);
        }
        if (failSecond)
            return E_FAIL;
        out->tymed = TYMED_HGLOBAL;
        out->hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes.size());
        auto *p = GlobalLock(out->hGlobal);
        if (!p)
            return E_OUTOFMEMORY;
        memcpy(p, bytes.data(), bytes.size());
        GlobalUnlock(out->hGlobal);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC **out) override {
        if (direction != DATADIR_GET)
            return E_NOTIMPL;
        FORMATETC list[] = {{descriptor(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
                            {contents(), nullptr, DVASPECT_CONTENT, 0, TYMED_ISTREAM},
                            {contents(), nullptr, DVASPECT_CONTENT, 1, TYMED_HGLOBAL}};
        return SHCreateStdEnumFmtEtc(3, list, out);
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }
};
struct Reset {
    ~Reset() { OleSetClipboard(nullptr); }
};
void spin(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
void writeFile(const QString &path, const QByteArray &bytes) {
    QFile f(path);
    check(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), "fixture");
}
} // namespace
int main(int argc, char **argv) {
    try {
        isolate();
        QApplication app(argc, argv);
        prepareAppearance(app);
        QTemporaryDir scratch;
        check(scratch.isValid(), "temp");
        const auto dir = scratch.filePath("xwechat_files/wxid_example/msg/file/2026-06");
        check(QDir().mkpath(dir), "chat directory");
        const auto png = read(QDir(app.arguments().at(1)).filePath("试卷 01.png"));
        const auto file = QDir(dir).filePath("试卷 01.png");
        writeFile(file, png.left(300));
        writeFile(file + ".tmp", "not finished");
        writeFile(QDir(dir).filePath("messages.db"), "not a document");
        check(Inbox::wechat(file) && Inbox::snapshotRequired(file, {}, {}), "chat classification");
        check(Inbox::scan(QFileInfo(dir).absolutePath(), true).entries.size() == 1, "skip database and tmp");
        check(!Inbox::canBrowse(scratch.filePath("xwechat_files"), true), "prevent account root");
        check(!Inbox::check(file, true).complete, "partial PNG");
        Inbox::Pending state;
        check(!state.observe({"a", 1, true}, 0) && !state.observe({"b", 2, true}, 640) &&
                  !state.observe({"b", 2, true}, 900) && state.observe({"b", 2, true}, 1350) &&
                  !state.observe({"b", 2, true}, 2300),
              "identity change requires stability");
        Inbox::Pending timeout;
        check(!timeout.observe({}, 59000) && !timeout.observe({}, 60000) && timeout.expired, "timeout");
        Shelf shelf(scratch.filePath("shelf"));
        shelf.load();
        Window w(shelf, false);
        w.showEdge(true);
        QMimeData partial;
        partial.setUrls({QUrl::fromLocalFile(file)});
        check(w.receive(&partial), "enqueue");
        spin(900);
        check(shelf.items().isEmpty() && w.edgePanel()->isExpanded(), "keep waiting");
        writeFile(file, png);
        spin(2300);
        settle(w);
        check(shelf.items().size() == 1 && shelf.items().first().kind == "wechat" &&
                  shelf.items().first().path != file && read(shelf.items().first().path) == png,
              "stable observed");
        check(QFile::remove(file) && read(shelf.items().first().path) == png, "source expiry");
        std::cout << "PASS delayed PNG, filtering, changing/waiting, timeout and snapshot independence\n"
                  << std::flush;
        Source source;
        source.items = {{"附件.txt", QByteArray("from stream")}, {"第二份.png", png}};
        auto packet = Streams::extract(&source);
        if (!packet->error.isEmpty())
            std::cerr << qUtf8Printable(packet->error) << std::endl;
        check(packet->files.size() == 2 && read(packet->files[0]) == source.items.first().second &&
                  read(packet->files[1]) == png,
              "IStream and HGLOBAL");
        check(read(packet->files[0] + ":Zone.Identifier").contains("ZoneId=3"), "download zone");
        source.adjustment = 29;
        check(Streams::extract(&source)->files.isEmpty(), "truncated binary");
        source.adjustment = 0;
        source.failSecond = true;
        check(Streams::extract(&source)->files.isEmpty(), "do not import partial group");
        source.failSecond = false;
        for (QString name :
             QStringList{"../escape.txt", "a\\b", "a:fork", "demo.exe", "con.txt", "item.part"}) {
            source.items[0].first = name;
            check(Streams::extract(&source)->files.isEmpty(), "reject unsafe descriptor");
        }
        source.items[0].first = "附件.txt";
        std::cout << "PASS two virtual formats, lengths, zone and safe names\n" << std::flush;
        source.reads = 0;
        require(OleSetClipboard(&source), "supply virtual files");
        Reset reset;
        QCoreApplication::processEvents();
        auto *data = app.clipboard()->mimeData();
        for (auto &name : data->formats())
            std::cout << qUtf8Printable(name) << " ";
        std::cout << std::endl;
        std::cout << "classify=" << int(Transfer::classify(data)) << " hasUrls=" << data->hasUrls()
                  << " offered=" << Streams::offered(data) << std::endl;
        check(Transfer::classify(data) == Transfer::Content::Streams, "Qt virtual MIME bridge");
        check(source.reads == 0, "drag type inspection must not consume streams");
        check(w.receive(data), "receive virtual");
        settle(w);
        check(shelf.items().size() == 3 && shelf.items().last().kind == "stream" &&
                  read(shelf.items().last().path) == png &&
                  read(shelf.items()[1].path) == source.items.first().second,
              "Qt OLE exact bytes");
        check(read(shelf.items().last().path + ":Zone.Identifier").contains("ZoneId=3"), "shelf zone");
        std::cout << "PASS Qt OLE virtual files to shelf, each index exactly once. count=" << source.reads
                  << std::endl;
        check(source.reads == 2, "repeated consumption");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Inbox FAIL " << e.what() << "\n";
        return 1;
    }
}
