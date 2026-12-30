#pragma once
#include <QString>
#include <QStringList>
#include <functional>

namespace WinOffice {
bool trustedLibreOffice(const QString &path);
bool supports(const QString &file);
void inspectPackage(const QString &file);
void run(const QString &engine, const QStringList &arguments, const QString &directory, int timeoutMs = 120000,
         const std::function<bool()> &poll = {});
} // namespace WinOffice
