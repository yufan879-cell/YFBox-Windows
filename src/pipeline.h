#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>

namespace Pipeline {
struct Action {
    QString key, group, title, detail;
};
struct Control {
    std::shared_ptr<std::atomic_bool> stop;
    std::function<void(int, int)> progress;
    void check() const;
    void report(int step, int total) const;
};
const QList<Action> &actions();
bool hasPack();
bool hasMedia();
bool requiresMedia(const QString &key, const QStringList &inputs);
bool missingComponents(const QString &key, const QStringList &inputs);
void fetchMedia(const Control &control);
bool hasTools();
void verifyPack();
bool requiresPack(const QString &key, const QStringList &inputs = {});
bool accepts(const QString &key, const QStringList &inputs);
QString issue(const QString &key, const QStringList &inputs);
QString label(const QString &key);
bool isOffice(const QString &path);
bool usesOffice(const QString &key, const QStringList &files);
QStringList run(const QString &key, const QStringList &inputs, const QJsonObject &options,
                const QString &workspace, const Control &control = {});
struct Flow {
    QString key, name, detail;
    QJsonArray steps;
    bool builtin = false;
};
QList<Flow> presets();
Flow parseFlow(const QByteArray &data);
QByteArray serialize(const Flow &flow);
QString preview(const Flow &flow, const QStringList &files);
QStringList runFlow(const Flow &flow, const QStringList &inputs, const QString &work,
                    const QString &officeEngine = {}, const Control &control = {});
} // namespace Pipeline
