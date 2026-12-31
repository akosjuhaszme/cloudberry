// SPDX-License-Identifier: MIT
#ifndef MEGACLIENT_H
#define MEGACLIENT_H

#include "MegaApi.h"
#include "DriveSync.h"
#include "BackgroundTimer.h"
#include <QDateTime>

#include <QFutureWatcher>
#include <QHash>
#include <QPair>
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

namespace bb { namespace system { class InvokeManager; class InvokeRequest; } }

// QML-facing MEGA client: sign in, browse folders, download files (read-only alpha).
class MegaClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY sessionChanged)
    // Two-factor sign-in: password accepted, waiting for the 6-digit code.
    Q_PROPERTY(bool needCode READ needCode NOTIFY sessionChanged)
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
    // "Always available" copies shown as a MEGA drive in the File Manager.
    Q_PROPERTY(int offlineCount READ offlineCount NOTIFY driveChanged)
    Q_PROPERTY(bool driveSyncing READ driveSyncing NOTIFY driveChanged)
    Q_PROPERTY(QString driveStatus READ driveStatus NOTIFY driveChanged)
    Q_PROPERTY(bool driveRegistered READ driveRegistered NOTIFY driveChanged)
    // New camera pictures go to "Camera Uploads" on MEGA.
    Q_PROPERTY(bool cameraUpload READ cameraUpload WRITE setCameraUpload NOTIFY driveChanged)
    // Minutes between background syncs (0 = off) and the last background result.
    Q_PROPERTY(int backgroundMinutes READ backgroundMinutes NOTIFY driveChanged)
    Q_PROPERTY(QString backgroundLast READ backgroundLast NOTIFY driveChanged)
    // Files another app handed over through the Share menu, waiting for a folder.
    Q_PROPERTY(QString sharedText READ sharedText NOTIFY sharedChanged)
    Q_PROPERTY(bool canUpload READ canUploadHere NOTIFY folderChanged)
    // The last downloaded file can be opened in the phone's own viewer.
    Q_PROPERTY(bool canOpenLast READ canOpenLast NOTIFY downloadChanged)
    Q_PROPERTY(QString sortText READ sortText NOTIFY folderChanged)

public:
    explicit MegaClient(QObject *parent = 0);

    bool loggedIn() const { return !m_session.sid.isEmpty(); }
    QString email() const;
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    QString folderTitle() const;
    bool canGoUp() const;
    QVariantList items() const { return m_items; }
    QString sortText() const;
    Q_INVOKABLE void nextSort();   // Name -> Newest first -> Largest first -> Name
    bool downloading() const { return m_downloading; }
    QString downloadText() const { return m_downloadText; }
    QString logText() const { return megaLogText(); }
    int moveCount() const { return m_moveSet.size(); }
    bool canMoveHere() const;
    bool inRubbish() const;
    int offlineCount() const { return m_offline.size(); }
    bool driveSyncing() const { return m_driveJob != 0; }
    QString driveStatus() const { return m_driveStatus; }
    bool driveRegistered() const;
    bool cameraUpload() const;
    void setCameraUpload(bool on);
    int backgroundMinutes() const;
    QString backgroundLast() const;
    Q_INVOKABLE bool copyLog();

    QString sharedText() const;
    Q_INVOKABLE void uploadShared();   // into the open folder
    Q_INVOKABLE void dropShared();
    bool canOpenLast() const { return !m_lastDownload.isEmpty() && !m_downloading; }
    Q_INVOKABLE void openLast();

    Q_INVOKABLE void login(const QString &email, const QString &password);
    Q_INVOKABLE void loginCode(const QString &code);
    Q_INVOKABLE void cancelCode();
    bool needCode() const { return !m_mfaUh.isEmpty(); }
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
    // Files of PhoneBackup into "Phone backup" in the Cloud Drive (made if missing); "" or why not.
    Q_INVOKABLE QString uploadBackup(const QVariantList &localPaths);
    Q_INVOKABLE void trashItems(const QVariantList &handles);   // into the Rubbish bin, never permanent
    Q_INVOKABLE void restoreItems(const QVariantList &handles); // out of the Rubbish bin, to where they were
    Q_INVOKABLE void startMove(const QVariantList &handles);
    // Public link of a file: made on MEGA and copied to the clipboard / turned off again.
    Q_INVOKABLE void copyLink(const QString &handle);
    Q_INVOKABLE void shareLink(const QString &handle);  // the same, then the phone's Share menu
    Q_INVOKABLE void removeLink(const QString &handle);
    Q_INVOKABLE QString newFolder(const QString &name); // in the open folder; "" or why not
    Q_INVOKABLE QString renameItem(const QString &handle, const QString &name); // "" or why not
    Q_INVOKABLE void moveHere();
    Q_INVOKABLE void cancelMove();
    // Marks / unmarks items as always available on the phone, then syncs.
    Q_INVOKABLE void setOffline(const QVariantList &handles, bool on);
    Q_INVOKABLE void syncDrive();
    // A phone-only file that was on MEGA once (deleted/moved there): upload it again.
    Q_INVOKABLE void uploadAgain(const QString &name);
    Q_INVOKABLE void showDrive(bool on);   // File Manager entry (root)
    Q_INVOKABLE QVariantList offlineItems() const;
    Q_INVOKABLE void nextBackgroundInterval();  // 30 -> 60 -> off -> 15 -> 30
    Q_INVOKABLE void tryBackgroundNow();

Q_SIGNALS:
    void sessionChanged();
    void busyChanged();
    void statusChanged();
    void folderChanged();
    void downloadChanged();
    void downloaded(const QString &path);
    void logChanged();
    void moveChanged();
    void driveChanged();
    void sharedChanged();

private Q_SLOTS:
    void onLoginDone();
    void onNodesDone();
    void onDownloadDone();
    void onUploadDone();
    void onProgressTick();
    void onLoginTick();
    void onLogTick();
    void onForeground();
    void onOpDone();
    void onDriveDone();
    void onDriveTick();
    void restoreDrive();
    void onBackgroundMessage(const QString &line);
    void updateBackground();
    void onInvoked(const bb::system::InvokeRequest &request);
    void onShareArmed();
    void onOpenAnswered();

private:
    void setBusy(bool b);
    void setStatus(const QString &s);
    void buildItems();
    void saveSession();
    void startNextTransfer();
    void startOp(const QStringList &handles, const QString &target, const QString &what, const MegaNode *node = 0);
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
    struct LoginJob { QString email, password, code, error; MegaSession session; QByteArray pwKey, uh; int apiError; LoginJob() : apiError(0) {} };
    QString m_mfaEmail;
    QByteArray m_mfaPwKey, m_mfaUh; // derived from the password, kept only until the code is entered
    void wipeMfa();
    struct NodesJob { MegaSession session; QList<MegaNode> nodes; QString error; };
    struct DownloadJob { MegaSession session; MegaNode node; QString path, error; QAtomicInt progress, cancel; };
    LoginJob *m_loginJob;
    NodesJob *m_nodesJob;
    DownloadJob *m_downloadJob;
    struct UploadJob { MegaSession session; QString path, target, makeIn, name, error, handle; qint64 size; QAtomicInt progress, cancel; };
    UploadJob *m_uploadJob;
    QFutureWatcher<void> m_uploadWatcher;
    static void runUpload(UploadJob *job);
    QString m_backupFolder;        // made during this upload, not in m_nodes yet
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
    struct OpJob { MegaSession session; QStringList handles, targets; QString target, what, error, link; MegaNode node; QList<MegaNode> nodes; int done; };
    OpJob *m_opJob;
    QFutureWatcher<void> m_opWatcher;
    static void runOp(OpJob *job);
    QStringList m_offline;
    DriveJob *m_driveJob;
    QFutureWatcher<void> m_driveWatcher;
    QTimer m_driveTimer;      // sync every 15 min while the app is open
    QTimer m_driveProgress;
    QString m_driveStatus;
    QDateTime m_lastDriveSync;
    QDateTime m_lastRefresh;
    QString m_seenBackgroundLast; // refresh the list when the background program reports a run
    int m_tickCount;
    QString localFolderPath() const; // phone copy of the open folder if it is Always available
    static void runDrive(DriveJob *job);
    BackgroundTimer *m_background;
    bb::system::InvokeManager *m_invoke;
    QStringList m_shared;      // local paths from the Share menu
    QString m_lastDownload;
    bool m_shareLink;          // the link being made goes to the Share menu
    QString m_downloadText;

    static void runLogin(LoginJob *job);
    static void runNodes(NodesJob *job);
    static void runDownload(DownloadJob *job);
};

#endif
