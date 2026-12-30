#pragma once
#include "inbox.h"
#include "visual.h"

// Reads only the directory explicitly selected by the user. No background watcher.
class LocalBrowser final : public QWidget {
  public:
    explicit LocalBrowser(QString settings, bool wechat, QWidget *parent = nullptr);
    ~LocalBrowser() override;
    std::function<void(const QStringList &, bool)> receiveFiles;
    std::function<void(const QString &)> directoryChanged;
    QString directory() const { return folder; }
    void connectFolder(const QString &path);
    void open(const QString &search = {});
    void cancel();
    void choose();
    void refresh();

  private:
    const QString settingsFile;
    const bool chat;
    QString folder, current;
    Inbox::Page page;
    Inbox::Stop stop;
    QLineEdit *filter;
    QComboBox *kind, *age;
    QListWidget *list;
    QLabel *status, *where;
    QPushButton *import, *parentDir;
    void redraw();
    void bring();
    void setPath(const QString &path);
};
