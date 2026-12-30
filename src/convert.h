#pragma once
#include <QString>
#include <QStringList>
#include <QImage>

// Call from a worker. Give each operation an existing, private, empty output
// directory. Failures throw std::runtime_error with a UTF-8 message.
namespace Convert {
QString officePath();
bool saveOfficePath(const QString &engine);
QString preferredEngine(const QString &file);
bool hasNativeOffice(const QString &file);
bool trustedOfficePath(const QString &engine);
QString nativeOffice();
bool isImage(const QString &path);
bool allowedImageFormat(QByteArray format);
bool isOffice(const QString &path);
QImage clipboardImage(const QString &file);
QString imagesToPdf(const QStringList &files, const QString &outputDir, QString name = {});
QString reencode(const QString &file, const QString &outputDir, const QString &format, int quality = 90,
                 int edge = 0, int rotate = 0);
struct OfficeResult {
    QString path, error;
};
// Adjacent, small, same-format documents may share one temporary LibreOffice
// process. Each completed PDF is checked and returned in its original slot.
int officeGroupSize(const QStringList &files, int first, const QString &engine);
QList<OfficeResult> officeToPdfs(const QStringList &files, const QString &outputDir, const QString &engine);
QString officeToPdf(const QString &file, const QString &outputDir, const QString &engine);
} // namespace Convert
