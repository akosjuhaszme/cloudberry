// SPDX-License-Identifier: MIT
#ifndef MEGACLIENT_H
#define MEGACLIENT_H

#include "MegaApi.h"

#include <QFutureWatcher>
#include <QHash>
#include <QPair>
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
    // Items picked with "Move", waiting for "Move here".
    Q_PROPERTY(int moveCount READ moveCount NOTIFY moveChanged)
    Q_PROPERTY(bool canMoveHere READ canMoveHere NOTIFY moveChanged)
    Q_PROPERTY(bool inRubbish READ inRubbish NOTIFY folderChanged)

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
    int moveCount() const { return m_moveSet.size(); }
    bool canMoveHere() const;
    bool inRubbish() const;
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
    // Several items at once (handles from the list, or local file paths).
    Q_INVOKABLE void downloadMany(const QVariantList &handles);
    Q_INVOKABLE void uploadMany(const QVariantList &localPaths);
    Q_INVOKABLE void trashItems(const QVariantList &handles);   // into the Rubbish bin, never permanent
    Q_INVOKABLE void startMove(const QVariantList &handles);
    Q_INVOKABLE void moveHere();
    Q_INVOKABLE void cancelMove();

Q_SIGNALS:
    void sessionChanged();
    void busyChanged();
    void statusChanged();
    void folderChanged();
    void downloadChanged();
    void downloaded(const QString &path);
    void logChanged();
    void moveChanged();

private Q_SLOTS:
    void onLoginDone();
    void onNodesDone();
    void onDownloadDone();
    void onUploadDone();
    void onProgressTick();
    void onLoginTick();
    void onLogTick();
    void onOpDone();

private:
    void setBusy(bool b);
    void setStatus(const QString &s);
    void buildItems();
    void saveSession();
    QString uniquePath(const QString &name) const;
    void startNextTransfer();
    void startOp(const QStringList &handles, const QString &target, const QString &what);
    bool isInside(const QString &handle, const QString &ancestor) const;
    QString queuePrefix() const;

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
    QStringList m_downloadQueue;        // node handles
    QList<QPair<QString, QString> > m_uploadQueue; // local path, target folder
    int m_queueTotal, m_queueDone, m_queueFailed;
    QString m_lastError;
    QStringList m_moveSet;
    struct OpJob { MegaSession session; QStringList handles; QString target, what, error; int done; };
    OpJob *m_opJob;
    QFutureWatcher<void> m_opWatcher;
    static void runOp(OpJob *job);
    QString m_downloadText;

    static void runLogin(LoginJob *job);
    static void runNodes(NodesJob *job);
    static void runDownload(DownloadJob *job);
};

#endif
