#include "winoffice.h"
#include "winfiles.h"
#include <objbase.h>
#include <urlmon.h>
#include <msopc.h>
#include <QDir>
#include <QFileInfo>
#include <stdexcept>

namespace {
struct Apartment {
    HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    }
};
template <class T> struct Ref {
    T *ptr = nullptr;
    ~Ref() {
        if (ptr)
            ptr->Release();
    }
    T *operator->() const { return ptr; }
};
void require(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("无法解析办公文档，请确认文件未损坏、未加密且格式正确。");
}
void checkLinks(IOpcRelationshipSet *links) {
    Ref<IOpcRelationshipEnumerator> list;
    require(links->GetEnumerator(&list.ptr));
    BOOL next = FALSE;
    for (;;) {
        require(list->MoveNext(&next));
        if (!next)
            return;
        Ref<IOpcRelationship> relation;
        require(list->GetCurrent(&relation.ptr));
        OPC_URI_TARGET_MODE mode{};
        require(relation->GetTargetMode(&mode));
        if (mode == OPC_URI_TARGET_MODE_EXTERNAL) {
            LPWSTR type = nullptr;
            require(relation->GetRelationshipType(&type));
            const QString value = QString::fromWCharArray(type);
            CoTaskMemFree(type);
            if (!value.endsWith("/hyperlink"))
                throw std::runtime_error("文档包含外部引用。请先在办公软件中移除链接的图片、模板或数据源。");
        }
    }
}
} // namespace

void WinOffice::inspectPackage(const QString &file) {
    Apartment apartment;
    if (apartment.initialized != RPC_E_CHANGED_MODE)
        require(apartment.initialized);
    Ref<IOpcFactory> factory;
    require(CoCreateInstance(__uuidof(OpcFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory.ptr)));
    Ref<IStream> stream;
    require(factory->CreateStreamOnFile(WinFiles::wide(QDir::toNativeSeparators(file)), OPC_STREAM_IO_READ,
                                        nullptr, FILE_ATTRIBUTE_NORMAL, &stream.ptr));
    Ref<IOpcPackage> package;
    require(factory->ReadPackageFromStream(stream.ptr, OPC_READ_DEFAULT, &package.ptr));
    Ref<IOpcRelationshipSet> root;
    require(package->GetRelationshipSet(&root.ptr));
    checkLinks(root.ptr);
    Ref<IOpcPartSet> parts;
    require(package->GetPartSet(&parts.ptr));
    Ref<IOpcPartEnumerator> list;
    require(parts->GetEnumerator(&list.ptr));
    const auto ext = QFileInfo(file).suffix().toLower();
    const auto expected = ext == "docx"   ? "wordprocessingml.document.main+xml"
                          : ext == "xlsx" ? "spreadsheetml.sheet.main+xml"
                                          : "presentationml.presentation.main+xml";
    bool mainPart = false;
    BOOL next = FALSE;
    for (int count = 0;; ++count) {
        require(list->MoveNext(&next));
        if (!next)
            break;
        if (count >= 25000)
            throw std::runtime_error("文档组件过多，请拆分后再试。");
        Ref<IOpcPart> part;
        require(list->GetCurrent(&part.ptr));
        LPWSTR type = nullptr;
        require(part->GetContentType(&type));
        const auto t = QString::fromWCharArray(type).toLower();
        CoTaskMemFree(type);
        if (t.contains("macroenabled") || t.contains("vbaproject") || t.contains("activex") ||
            t.contains("oleobject") || t.contains("externallink") || t.contains("connections+xml") ||
            t.contains("querytable") || t.contains("macrosheet"))
            throw std::runtime_error("暂不转换包含宏、外部数据源或嵌入对象的文档。");
        if (t.endsWith(expected))
            mainPart = true;
        Ref<IOpcRelationshipSet> links;
        require(part->GetRelationshipSet(&links.ptr));
        checkLinks(links.ptr);
    }
    if (!mainPart)
        throw std::runtime_error("文档类型与扩展名不匹配，请另存为 DOCX、XLSX 或 PPTX。");
}
