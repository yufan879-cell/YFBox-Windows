#include "pipeline.h"
#include "convert.h"
#include "shelf.h"
#include <QtGui>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool ok, const char *text) {
    if (!ok)
        throw std::runtime_error(text);
    ++checks;
}
QByteArray read(const QString &path) {
    QFile f(path);
    check(f.open(QFile::ReadOnly), "fixture read");
    return f.readAll();
}
void put(const QString &path, const QByteArray &data) {
    QFile f(path);
    check(f.open(QFile::NewOnly | QFile::WriteOnly) && f.write(data) == data.size(), "write");
}
template <class F> void rejects(F task) {
    try {
        task();
    } catch (const std::exception &) {
        ++checks;
        return;
    }
    throw std::runtime_error("expected failure");
}
} // namespace
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("YFBox");
    try {
        const auto args = app.arguments();
        const auto extended = args.contains("--extended");
        const auto office = args.indexOf("--office");
        const auto out = args.indexOf("--results");
        const auto video = args.indexOf("--video");
        const auto engine = office > 0 ? QDir::fromNativeSeparators(args.at(office + 1)) : QString();
        const auto results = out > 0 ? QDir::fromNativeSeparators(args.at(out + 1)) : QString();
        if (!results.isEmpty())
            check(!QFileInfo::exists(results) && QDir().mkpath(results), "fresh results");
        QTemporaryDir input;
        check(input.isValid(), "invalid temp root");
        QDir samples(args.at(1));
        const auto photos = QStringList{samples.filePath("试卷 01.png"), samples.filePath("试卷 02.jpg")};
        const auto docs =
            QStringList{samples.filePath("中文公式图表.docx"), samples.filePath("测量数据 求和.xlsx"),
                        samples.filePath("运动实验 两页.pptx")};
        QMap<QString, QByteArray> baseline;
        for (auto &file : photos + docs)
            baseline[file] = read(file);
        const auto notes = input.filePath("课后笔记.md");
        const auto article = input.filePath("本地页面.html");
        put(notes, QString("# 运动实验\n\n1. 速度\n2. 加速度\n\n**部分 2**").toUtf8());
        put(article, QString("<h1>实验数据</h1><p>温度 20℃</p><img src='file:///unavailable.bmp'>").toUtf8());
        const auto word = input.filePath("练习.rtf");
        put(word, "{\\rtf1\\ansi\\deff0 {\\fonttbl{\\f0 Arial;}}\\f0\\fs32 A test document for YF box.\\par}");
        int calls = 0;
        auto fresh = [&] {
            const auto path = input.filePath("run-" + QString::number(++calls));
            check(QDir().mkdir(path), "workdir");
            return path;
        };
        auto run = [&](QString key, QStringList files, QJsonObject cfg = QJsonObject()) {
            auto list = Pipeline::run(key, files, cfg, fresh());
            check(!list.isEmpty(), "no result");
            for (const auto &f : list)
                check(QFileInfo(f).isFile() && QFileInfo(f).size() > 0 && f.startsWith(input.path() + "/"),
                      "bad output");
            std::cout << "PASS " << key.toStdString() << " " << list.size() << " files" << std::endl;
            return list;
        };
        auto pdf = run("pdf", photos);
        for (const auto &format : {"webp", "jpg", "tiff", "bmp", "png"}) {
            auto made =
                run(QString("image-") + format, photos, {{"edge", 540}, {"rotate", 90}, {"quality", 84}});
            const auto image = QImage(made.first());
            check(image.width() == 540 && image.height() < 540, "size/rotation");
        }
        auto plain = run("plain", {notes, article});
        check(read(plain.first()).contains(QString("运动实验").toUtf8()), "markdown plain text");
        auto printed = run("text", {notes, article});
        check(read(printed.last()).startsWith("%PDF-"), "text print");
        if (!results.isEmpty())
            for (const auto &p : printed)
                check(QFile::copy(p, QDir(results).filePath("text-" + QFileInfo(p).fileName())),
                      "capture text PDF");
        auto packed = run("zip", photos);
        auto unpacked = run("unzip", packed);
        check(unpacked.size() == 2 && read(unpacked[0]) == read(photos[0]) &&
                  read(unpacked[1]) == read(photos[1]),
              "zip roundtrip");
        auto renamed = run("rename", photos, {{"name", "课程"}, {"start", 99}});
        check(renamed.last().endsWith("课程 100.jpg") && read(renamed.last()) == read(photos.last()), "rename");
        auto repeat = run("duplicates", {photos.first(), renamed.first(), photos.last()});
        check(read(repeat.first()).contains(QString("1 组相同内容").toUtf8()), "duplicate");
        rejects([&] { run("rename", photos, {{"name", "../bad"}}); });
        rejects([&] { run("unknown", photos); });
        rejects([&] { run("office", photos); });
        auto abort = std::make_shared<std::atomic_bool>(true);
        rejects([&] { Pipeline::run("zip", photos, {}, fresh(), {abort, {}}); });
        auto presets = Pipeline::presets();
        check(presets.size() == 9, "preset count");
        for (const auto &f : presets) {
            const auto saved = Pipeline::serialize(f);
            const auto restored = Pipeline::parseFlow(saved);
            check(f.steps == restored.steps && restored.name == f.name && !restored.builtin, "JSON roundtrip");
        }
        for (const auto &bad : {R"({"version":1,"name":"bad","steps":[{"op":"cmd"}]})",
                                R"({"version":1,"name":"bad","steps":[{"op":"zip","name":"../evil"}]})",
                                R"({"version":1,"name":"bad","steps":[{"op":"zip","engine":"external"}]})",
                                R"({"version":1,"name":"bad","steps":[{"op":"natural"}]})",
                                R"({"version":1,"name":"bad","steps":[{"op":"image-jpg","quality":500}]})"})
            rejects([&] { Pipeline::parseFlow(bad); });
        if (extended) {
            Pipeline::verifyPack();
            if (Pipeline::hasMedia()) {
                rejects([] { Pipeline::fetchMedia({}); });
                const auto heic = args.indexOf("--heic");
                if (heic > 0) {
                    const auto path = QDir::fromNativeSeparators(args.at(heic + 1));
                    const auto original = read(path);
                    auto images = run("image-png", {path});
                    check(QImage(images.first()).size() == QSize(148, 110) && read(path) == original,
                          "HEIC conversion");
                }
            }
            run("image-avif", {photos.first()});
            run("merge", pdf + photos);
            const auto extracted = run("pdf-text", printed.mid(0, 1));
            check(read(extracted[0]).contains(QString("运动实验").toUtf8()), "Chinese text layer missing");
            run("ocr", photos);
            run("pdf-ocr", pdf, {{"pages", "1"}});
            run("extract7", run("pack7", photos));
        }
        if (!engine.isEmpty()) {
            check(Convert::trustedOfficePath(engine), "untrusted office engine");
            auto result = run("office", QStringList{word}, {{"engine", engine}});
            check(read(result.first()).startsWith("%PDF-"), "rtf");
        }
        for (const auto &flow : presets) {
            auto files = photos;
            if (flow.key == "exam" && !extended)
                continue;
            if (flow.key == "study") {
                if (!extended)
                    continue;
                files = pdf + photos;
                if (!engine.isEmpty())
                    files << docs.first();
            } else if (flow.key == "course" || flow.key == "lab") {
                if (engine.isEmpty())
                    continue;
                files = flow.key == "course" ? docs : docs.mid(0, 2);
            } else if (flow.key == "video") {
                if (!extended || video < 0)
                    continue;
                files = QStringList{QDir::fromNativeSeparators(args.at(video + 1))};
            }
            auto outputs = Pipeline::runFlow(flow, files, fresh(), engine);
            check(!outputs.isEmpty(), "empty flow");
            for (const auto &p : outputs) {
                check(QFileInfo(p).size() > 0 && p.startsWith(input.path() + "/"), "flow output");
                if (!results.isEmpty())
                    check(QFile::copy(p, QDir(results).filePath(flow.key + "-" + QFileInfo(p).fileName())),
                          "flow capture");
            }
            std::cout << "PASS flow " << flow.key.toStdString() << " " << outputs.size() << " outputs"
                      << std::endl;
        }
        for (auto it = baseline.constBegin(); it != baseline.constEnd(); ++it)
            check(read(it.key()) == it.value(), "source changed");
        std::cout << "PASS " << checks << " checks, " << calls << " jobs" << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Pipeline FAIL " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
