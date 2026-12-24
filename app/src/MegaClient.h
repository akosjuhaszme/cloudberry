// SPDX-License-Identifier: MIT
#ifndef MEGACLIENT_H
#define MEGACLIENT_H

#include "MegaApi.h"

#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

// QML-facing MEGA client: sign in, browse folders, download files (read-only alpha).
class MegaClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY sessionChanged)
    Q_PROPERTY(QString email READ email NOTIFY sessionChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString folderTitle READ folderTitle NOTIFY folderChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY folderChanged)
    // Each item: { handle, title, description, folder (bool) }
    Q_PROPERTY(QVariantList items READ items NOTIFY folderChanged)
    Q_PROPERTY(bool downloading READ downloading NOTIFY downloadChanged)
    Q_PROPERTY(QString downloadText READ downloadText NOTIFY downloadChanged)
    Q_PROPERTY(QString logText READ logText NOTIFY logChanged)

public:
    explicit MegaClient(QObject *parent = 0);

    bool loggedIn() const { return !m_session.sid.isEmpty(); }
    QString email() const;
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    QString folderTitle() const;
    bool canGoUp() const;
    QVariantList items() const { return m_items; }
    bool downloading() const { return m_downloading; }
    QString downloadText() const { return m_downloadText; }
    QString logText() const { return megaLogText(); }
    Q_INVOKABLE bool copyLog();

    Q_INVOKABLE void login(const QString &email, const QString &password);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openFolder(const QString &handle);
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void showRubbish();
    Q_INVOKABLE void download(const QString &handle);
    Q_INVOKABLE void cancelDownload();
    // Uploads a local file into the current folder as a new file (never overwrites).
    Q_INVOKABLE void upload(const QString &localPath);
    Q_INVOKABLE bool canUploadHere() const;

Q_SIGNALS:
    void sessionChanged();
    void busyChanged();
    void statusChanged();
    void folderChanged();
    void downloadChanged();
    void downloaded(const QString &path);
    void logChanged();

private Q_SLOTS:
    void onLoginDone();
    void onNodesDone();
    void onDownloadDone();
    void onUploadDone();
    void onProgressTick();
    void onLoginTick();
    void onLogTick();

private:
    void setBusy(bool b);
    void setStatus(const QString &s);
    void buildItems();
    void saveSession();
    QString uniquePath(const QString &name) const;

    QSettings m_settings;
    MegaSession m_session;
    QList<MegaNode> m_nodes;
    QHash<QString, int> m_index;   // handle -> m_nodes index
    QString m_folder;              // current folder handle
    QString m_rootHandle;          // Cloud Drive
    QVariantList m_items;
    bool m_busy;
    QString m_status;

    // Running jobs (one of each at a time).
    struct LoginJob { QString email, password, error; MegaSession session; };
    struct NodesJob { MegaSession session; QList<MegaNode> nodes; QString error; };
    struct DownloadJob { MegaSession session; MegaNode node; QString path, error; QAtomicInt progress, cancel; };
    LoginJob *m_loginJob;
    NodesJob *m_nodesJob;
    DownloadJob *m_downloadJob;
    struct UploadJob { MegaSession session; QString path, target, name, error, handle; qint64 size; QAtomicInt progress, cancel; };
    UploadJob *m_uploadJob;
    QFutureWatcher<void> m_uploadWatcher;
    static void runUpload(UploadJob *job);
    QFutureWatcher<void> m_loginWatcher;
    QFutureWatcher<void> m_nodesWatcher;
    QFutureWatcher<void> m_downloadWatcher;
    QTimer m_progressTimer;
    QTimer m_loginTimer;
    QTimer m_logTimer;
    int m_logSerial;
    bool m_downloading;
    QString m_downloadText;

    static void runLogin(LoginJob *job);
    static void runNodes(NodesJob *job);
    static void runDownload(DownloadJob *job);
};

#endif
