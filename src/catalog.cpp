#include "pipeline.h"
#include "convert.h"
#include "inbox.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <algorithm>

namespace Pipeline {
const QList<Action> &actions() {
    static const QList<Action> list{
        {"pdf", "图片", "图片合成 A4 PDF", "按所选顺序排版，一张图片一页，自动留白。多帧图片取首帧。"},
        {"image-jpg", "图片", "转为 JPG", "透明区域填充白色。可限制长边和调整画质。"},
        {"image-png", "图片", "转为 PNG", "无损保存图像，保留透明像素。多帧输入取首帧。"},
        {"image-webp", "图片", "转为 WebP", "适合网页和分享，支持透明背景。"},
        {"image-tiff", "图片", "转为 TIFF", "保存一张静态图片用于归档或打印。"},
        {"image-bmp", "图片", "转为 BMP", "生成兼容常见 Windows 工具的位图。"},
        {"image-avif", "图片", "转为 AVIF", "高压缩率的静态图，编码速度较慢。"},
        {"image-gif", "图片", "转为 GIF 静态图", "以 256 色以内的调色板保存首帧。"},
        {"stitch", "图片", "拼接长图", "可竖排或横排，短边居中，输出 PNG。"},
        {"scan", "图片", "试卷增强与纠偏", "按文字方向微调倾斜，裁去白边。可保留彩色笔迹。"},
        {"exam", "图片", "试卷整理成 PDF", "轻度纠偏和白边处理，排成 A4，支持连续页码。"},
        {"ocr", "图片", "识别图片文字", "调用 Windows 本机 OCR，按所选顺序生成 UTF-8 文本。"},
        {"office", "文档", "办公文档转 PDF",
         "DOCX、XLSX、PPTX 可用本机 Office。旧版和开放格式需 LibreOffice。"},
        {"text", "文档", "文本与网页转 PDF",
         "支持 UTF-8、带 BOM 的文本与 CSV、Markdown 和本地 HTML。不加载外部资源。"},
        {"plain", "文档", "提取网页或 Markdown 正文", "移除标记后写成 UTF-8 文本。"},
        {"merge", "PDF", "合并 PDF 与图片", "按列表顺序合并。自动移除原交互批注和表单，请检查转换结果。"},
        {"pages", "PDF", "提取与重排页面",
         "输入 3,1-2,5 表示先取第 3 页，再取第 1、2、5 页。省略的页不会写入。"},
        {"split", "PDF", "逐页拆分", "每页另存为单独的 PDF，支持指定页码。"},
        {"pdf-rotate", "PDF", "旋转页面", "顺时针旋转所选页面后输出一份新 PDF。仅写入所选页。"},
        {"pdf-png", "PDF", "每页导出 PNG", "将所选页面渲染为无损图片，一页一张。"},
        {"pdf-jpg", "PDF", "每页导出 JPG", "按清晰度和画质导出每一页，可直接发给微信好友。"},
        {"pdf-optimize", "PDF", "压缩内容流", "保留文字和矢量内容，移除交互批注。已压缩文档未必会变小。"},
        {"pdf-small", "PDF", "生成精简扫描版", "将页面重新压成图片 PDF，文字层、表单和链接不会保留。"},
        {"pdf-text", "PDF", "导出文字层", "提取 PDF 自带的文字层。扫描件请使用文字识别。"},
        {"pdf-ocr", "PDF", "扫描 PDF 文字识别", "按页渲染，交给 Windows OCR，合成一份文本。"},
        {"video-small", "视频", "视频压缩与分享", "输出 H.264 MP4，默认限制长边 1280，保留首条音轨。"},
        {"video-mp4", "视频", "转为 MP4", "H.264 + AAC，适合主流播放器。"},
        {"video-mov", "视频", "转为 MOV", "输出 H.264 MOV 视频。"},
        {"video-mkv", "视频", "转为 MKV", "输出 H.264 MKV 视频。"},
        {"video-webm", "视频", "转为 WebM", "输出 VP9 视频，含音轨时使用 Opus。"},
        {"video-gif", "视频", "制作 GIF 动图", "从指定秒数开始截取最多 30 秒，宽度不超过 800 像素。"},
        {"frame", "视频", "提取视频画面", "从指定时间取一帧，另存为 PNG。"},
        {"audio-mp3", "音频", "转为 MP3", "提取视频的第一条音轨或转换音频，可调整码率。"},
        {"audio-wav", "音频", "转为 WAV", "输出未压缩的 16 位 PCM 音频。"},
        {"audio-m4a", "音频", "转为 M4A", "以 AAC 编码，封装为 M4A。"},
        {"audio-aac", "音频", "转为 AAC", "输出 AAC 编码音频。"},
        {"audio-flac", "音频", "转为 FLAC", "生成无损压缩格式。"},
        {"audio-ogg", "音频", "转为 OGG", "以 Vorbis 编码，封装为 OGG。"},
        {"audio-opus", "音频", "转为 Opus", "适合语音或讲座录音。"},
        {"zip", "整理", "打包 ZIP", "保留原文件。同名文件自动编号，不覆盖。"},
        {"unzip", "整理", "解开 ZIP", "将普通文件平铺到文件站，不执行脚本，不覆盖同名文件。"},
        {"pack7", "整理", "压缩为 7z", "生成一个 7z 包，输入文件名需要互不相同。"},
        {"extract7", "整理", "解开 7z、RAR 或 ZIP", "只解出普通文件。加密、分卷、程序及链接会被拒绝。"},
        {"rename", "整理", "批量命名副本", "按顺序给所选文件生成编号副本，不修改原件名。"},
        {"organize", "整理", "按类型分类打包", "图片、文档等放入对应的 ZIP 子目录，同名自动加号。"},
        {"duplicates", "整理", "查找重复内容",
         "先按字节数分组，再按 SHA-256 比对。仅生成报告，保留全部文件。"}};
    return list;
}
QString label(const QString &key) {
    for (const auto &a : actions())
        if (a.key == key)
            return a.title;
    return {};
}
bool isOffice(const QString &path) {
    return Convert::isOffice(path);
}
bool hasPack() {
    const auto root = QDir(QCoreApplication::applicationDirPath() + "/Components");
    return root.exists("Runtime/python.exe") && root.exists("manifest.json") &&
           root.exists("SevenZip/7z.exe");
}
bool hasMedia() {
    const auto home = QDir(QCoreApplication::applicationDirPath());
    return home.exists("Components/Media/ffmpeg.exe") ||
           (home.exists("ExtraComponents/manifest.json") && home.exists("ExtraComponents/Media/ffmpeg.exe"));
}
bool requiresMedia(const QString &key, const QStringList &inputs) {
    if (key.startsWith("audio-") || key.startsWith("video-") || key == "frame")
        return true;
    if (key.startsWith("image-") || key == "pdf" || key == "merge" || key == "stitch" ||
        key == "scan" || key == "exam") {
        return std::any_of(inputs.begin(), inputs.end(), [](const QString &p) {
            const auto ext = QFileInfo(p).suffix().toLower();
            return ext == "heic" || ext == "heif";
        });
    }
    return false;
}
bool missingComponents(const QString &key, const QStringList &inputs) {
    return (requiresPack(key, inputs) && !hasPack()) || (requiresMedia(key, inputs) && !hasMedia());
}
bool hasTools() {
    return QFileInfo::exists(QCoreApplication::applicationDirPath() + "/YFBoxTools.exe");
}
bool requiresPack(const QString &key, const QStringList &inputs) {
    if (QStringList{"office", "text", "plain", "zip", "unzip", "organize", "rename", "duplicates", "ocr"}
            .contains(key))
        return false;
    if (key == "pdf" ||
        QStringList{"image-jpg", "image-png", "image-webp", "image-bmp", "image-tiff"}.contains(key)) {
        if (key.startsWith("image-") && !QImageWriter::supportedImageFormats().contains(
                                            key == "image-jpg" ? QByteArray("jpeg") : key.mid(6).toLatin1()))
            return true;
        return !std::all_of(inputs.begin(), inputs.end(), Convert::isImage);
    }
    return true;
}
bool usesOffice(const QString &key, const QStringList &inputs) {
    return key == "office" || (key == "merge" && std::any_of(inputs.begin(), inputs.end(), isOffice));
}
bool accepts(const QString &key, const QStringList &inputs) {
    if (label(key).isEmpty())
        return false;
    if (inputs.isEmpty())
        return true;
    for (const auto &p : inputs) {
        const auto ext = QFileInfo(p).suffix().toLower();
        const auto type = Inbox::category(p);
        const bool image = type == "图片";
        if (key == "pdf" || key.startsWith("image-") || key == "scan" || key == "stitch" || key == "exam") {
            if (!image)
                return false;
        } else if (key == "ocr") {
            if (!Convert::isImage(p))
                return false;
        } else if (key == "text" || key == "plain") {
            if (!QStringList{"txt", "md", "markdown", "csv", "html", "htm", "log"}.contains(ext))
                return false;
        } else if (key == "office") {
            if (!isOffice(p))
                return false;
        } else if (key == "merge") {
            if (!image && ext != "pdf" && !isOffice(p))
                return false;
        } else if (key == "pages" || key == "split" || key.startsWith("pdf-")) {
            if (ext != "pdf")
                return false;
        } else if (key.startsWith("video-") || key == "frame") {
            if (type != "视频" && ext != "gif")
                return false;
        } else if (key.startsWith("audio-")) {
            if (type != "视频" && type != "音频")
                return false;
        } else if (key == "unzip" && ext != "zip")
            return false;
        else if (key == "extract7" && !QStringList{"zip", "rar", "7z"}.contains(ext))
            return false;
    }
    return true;
}
QString issue(const QString &key, const QStringList &inputs) {
    if (!accepts(key, inputs))
        return "所选文件和这项操作不匹配。";
    if (key == "stitch" && inputs.size() == 1)
        return "请至少选择两张图片。";
    if (requiresPack(key, inputs) && !hasPack())
        return "请使用带有 Components 文件夹的便携版。";
    if (requiresMedia(key, inputs) && !hasMedia())
        return "请在「组件」页下载音视频与 HEIC 支持。";
    if (QStringList{"zip", "unzip", "ocr", "pdf-ocr", "organize"}.contains(key) && !hasTools())
        return "未找到随程序提供的 Windows 本地助手。";
    if (usesOffice(key, inputs) && Convert::officePath().isEmpty()) {
        for (const auto &p : inputs)
            if (isOffice(p) && !Convert::hasNativeOffice(p))
                return "没有适用的本机办公引擎，请在「组件」连接 LibreOffice。";
    }
    return {};
}
} // namespace Pipeline
