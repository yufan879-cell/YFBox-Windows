#pragma once
#include <QImage>
#include <QList>
#include <QString>
class QWidget;
namespace Support {
struct Code {
    QString channel;
    QImage image;
};
QList<Code> readCodes(const QString &directory);
void show(QWidget *parent);
} // namespace Support
