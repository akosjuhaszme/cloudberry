// SPDX-License-Identifier: MIT
#include "MegaClient.h"
#include "DavServer.h"
#include "LocalFiles.h"
#include <bb/cascades/Application>
#include <bb/cascades/Invocation>
#include <bb/cascades/InvokeQuery>
#include <bb/data/JsonDataAccess>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>
#include <QSet>

#include <QCoreApplication>
#include <QDateTime>
#include <bb/system/Clipboard>
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QtCore/QtConcurrentRun>

MegaClient::MegaClient(QObject *parent)
    : QObject(parent)
    , m_busy(false)
    , m_loginJob(0)
    , m_nodesJob(0)
    , m_downloadJob(0)
    , m_uploadJob(0)
    , m_queueTotal(0)
    , m_queueDone(0)
    , m_queueFailed(0)
    , m_opJob(0)
    , m_driveJob(0)
    , m_background(new BackgroundTimer(this))
    , m_invoke(new bb::system::InvokeManager(this))
    , m_shareLink(false)
    , m_downloading(false)
    , m_logSerial(-1)
    , m_tickCount(0)
{
    // "Move here" depends on the open folder.
    connect(this, SIGNAL(folderChanged()), this, SIGNAL(moveChanged()));
    connect(&m_logTimer, SIGNAL(timeout()), this, SLOT(onLogTick()));
    m_logTimer.start(1000);
    megaLog(QString("CloudBerry %1 started").arg(QCoreApplication::applicationVersion()));
    connect(&m_loginWatcher, SIGNAL(finished()), this, SLOT(onLoginDone()));
    connect(&m_nodesWatcher, SIGNAL(finished()), this, SLOT(onNodesDone()));
    connect(&m_downloadWatcher, SIGNAL(finished()), this, SLOT(onDownloadDone()));
    connect(&m_uploadWatcher, SIGNAL(finished()), this, SLOT(onUploadDone()));
    connect(&m_opWatcher, SIGNAL(finished()), this, SLOT(onOpDone()));
    connect(&m_driveWatcher, SIGNAL(finished()), this, SLOT(onDriveDone()));
    connect(&m_driveTimer, SIGNAL(timeout()), this, SLOT(syncDrive()));
    connect(&m_driveProgress, SIGNAL(timeout()), this, SLOT(onDriveTick()));
    m_driveTimer.setInterval(15 * 60 * 1000);
    m_driveProgress.setInterval(1000);
    m_offline = m_settings.value("drive/offline").toStringList();
    connect(m_background, SIGNAL(message(QString)), this, SLOT(onBackgroundMessage(QString)));
    // The request that started the app arrives here too, once the event loop runs.
    connect(m_invoke, SIGNAL(invoked(const bb::system::InvokeRequest &)),
            this, SLOT(onInvoked(const bb::system::InvokeRequest &)));
    // The system only takes timer requests from the app in the foreground.
    QTimer::singleShot(3000, this, SLOT(updateBackground()));
    QTimer::singleShot(4000, this, SLOT(restoreDrive()));
    connect(&m_progressTimer, SIGNAL(timeout()), this, SLOT(onProgressTick()));
    m_progressTimer.setInterval(500);
    connect(&m_loginTimer, SIGNAL(timeout()), this, SLOT(onLoginTick()));
    m_loginTimer.setInterval(1000);

    // The session (sid + master key) stays in the app's private settings so the
    // password is never stored; Sign out removes it.
    m_session.sid = m_settings.value("session/sid").toString();
    m_session.masterKey = QByteArray::fromBase64(m_settings.value("session/key").toByteArray());
    m_session.userHandle = m_settings.value("session/user").toString();
    m_seenBackgroundLast = m_settings.value("background/last").toString();
    if (m_settings.contains("background/memory"))
        megaLog("last background run: " + m_settings.value("background/memory").toString());
    if (bb::cascades::Application::instance())
        connect(bb::cascades::Application::instance(), SIGNAL(fullscreen()), this, SLOT(onForeground()));
    if (loggedIn())
        refresh();
}

// Back from the background: MEGA may have changed (background program, other devices),
// and the phone folder may have new files waiting for upload.
void MegaClient::onForeground()
{
    if (!loggedIn())
        return;
    buildItems();
    if (!m_lastRefresh.isValid() || m_lastRefresh.secsTo(QDateTime::currentDateTime()) > 30)
        refresh();
}

QString MegaClient::email() const
{
    return m_settings.value("session/email").toString();
}

void MegaClient::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    emit busyChanged();
}

void MegaClient::onLogTick()
{
    // Every 20 s: did the background program run since we last looked? Then reload the list.
    if (++m_tickCount % 20 == 0 && loggedIn()) {
        m_settings.sync();
        const QString last = m_settings.value("background/last").toString();
        if (last != m_seenBackgroundLast) {
            m_seenBackgroundLast = last;
            megaLog("background run seen (" + m_settings.value("background/memory").toString() + "), reloading the list");
            refresh();
        }
    }
    const int serial = megaLogSerial();
    if (serial != m_logSerial) {
        m_logSerial = serial;
        emit logChanged();
    }
}

bool MegaClient::copyLog()
{
    bb::system::Clipboard clipboard;
    clipboard.clear();
    const QString service = davLogText();
    return clipboard.insert("text/plain", (megaLogText() + (service.isEmpty() ? QString() : "\n\nFile Manager service:\n" + service)).toUtf8());
}

void MegaClient::setStatus(const QString &s)
{
    if (!s.isEmpty() && s != m_status && !s.startsWith(tr("MEGA asked for an anti-abuse check")))
        megaLog("status: " + s);
    m_status = s;
    emit statusChanged();
}

void MegaClient::runLogin(LoginJob *job)
{
    job->error = megaLogin(job->email, job->password, &job->session, job->code, &job->pwKey, &job->uh, &job->apiError);
    job->password.fill(QChar(' '));
}

void MegaClient::runNodes(NodesJob *job)
{
    job->error = megaFetchNodes(job->session, &job->nodes);
}

void MegaClient::runDownload(DownloadJob *job)
{
    job->error = megaDownload(job->session, job->node, job->path, &job->progress, &job->cancel);
}

void MegaClient::login(const QString &email, const QString &password)
{
    if (m_loginJob || email.trimmed().isEmpty() || password.isEmpty())
        return;
    m_loginJob = new LoginJob;
    m_loginJob->email = email.trimmed();
    m_loginJob->password = password;
    wipeMfa();
    m_settings.setValue("session/email", email.trimmed());
    setBusy(true);
    setStatus(tr("Signing in… (the password key takes a few seconds)"));
    m_loginTimer.start();
    m_loginWatcher.setFuture(QtConcurrent::run(&MegaClient::runLogin, m_loginJob));
}

void MegaClient::loginCode(const QString &code)
{
    if (m_loginJob || m_mfaUh.isEmpty() || code.trimmed().isEmpty())
        return;
    m_loginJob = new LoginJob;
    m_loginJob->email = m_mfaEmail;
    m_loginJob->code = code;
    m_loginJob->pwKey = m_mfaPwKey;
    m_loginJob->uh = m_mfaUh;
    setBusy(true);
    setStatus(tr("Checking the code…"));
    m_loginTimer.start();
    m_loginWatcher.setFuture(QtConcurrent::run(&MegaClient::runLogin, m_loginJob));
}

void MegaClient::wipeMfa()
{
    m_mfaPwKey.fill('\0');
    m_mfaUh.fill('\0');
    m_mfaPwKey.clear();
    m_mfaUh.clear();
    m_mfaEmail.clear();
}

void MegaClient::cancelCode()
{
    wipeMfa();
    setStatus(QString());
    emit sessionChanged();
}

void MegaClient::onLoginDone()
{
    m_loginTimer.stop();
    LoginJob *job = m_loginJob;
    m_loginJob = 0;
    setBusy(false);
    if (!job)
        return;
    if (!job->error.isEmpty()) {
        if (job->apiError == -26 && !job->uh.isEmpty()) {
            m_mfaEmail = job->email;
            m_mfaPwKey = job->pwKey;
            m_mfaUh = job->uh;
        } else if (job->apiError != 0 && job->apiError != -26) {
            wipeMfa();
        }
        job->pwKey.fill('\0');
        job->uh.fill('\0');
        setStatus(job->error);
        delete job;
        emit sessionChanged();
        return;
    }
    m_session = job->session;
    job->pwKey.fill('\0');
    job->uh.fill('\0');
    delete job;
    wipeMfa();
    saveSession();
    emit sessionChanged();
    refresh();
    updateBackground();
}

void MegaClient::saveSession()
{
    m_settings.setValue("session/sid", m_session.sid);
    m_settings.setValue("session/key", m_session.masterKey.toBase64());
    m_settings.setValue("session/user", m_session.userHandle);
    m_settings.sync();
}

void MegaClient::logout()
{
    cancelDownload();
    m_background->apply(0);
    if (m_driveJob)
        m_driveJob->cancel = 1;
    m_driveTimer.stop();
    m_session = MegaSession();
    m_settings.remove("session/sid");
    m_settings.remove("session/key");
    m_settings.remove("session/user");
    m_settings.sync();
    m_nodes.clear();
    m_index.clear();
    m_folder.clear();
    m_rootHandle.clear();
    m_items.clear();
    setStatus(QString());
    emit sessionChanged();
    emit folderChanged();
}

void MegaClient::refresh()
{
    if (!loggedIn() || m_nodesJob)
        return;
    m_nodesJob = new NodesJob;
    m_nodesJob->session = m_session;
    setBusy(true);
    setStatus(tr("Loading your files…"));
    m_nodesWatcher.setFuture(QtConcurrent::run(&MegaClient::runNodes, m_nodesJob));
}

// 0 = name, 1 = newest first, 2 = largest first. Ties and folders (no size) go by name.
static bool sortsBefore(const MegaNode *a, const MegaNode *b, int mode)
{
    if (mode == 1 && a->timestamp != b->timestamp)
        return a->timestamp > b->timestamp;
    if (mode == 2 && a->type == 0 && b->type == 0 && a->size != b->size)
        return a->size > b->size;
    return QString::localeAwareCompare(a->name, b->name) < 0;
}

QString MegaClient::sortText() const
{
    const int mode = m_settings.value("list/sort", 0).toInt();
    if (mode == 1)
        return tr("Sort: Newest first");
    if (mode == 2)
        return tr("Sort: Largest first");
    return tr("Sort: Name");
}

void MegaClient::nextSort()
{
    m_settings.setValue("list/sort", (m_settings.value("list/sort", 0).toInt() + 1) % 3);
    buildItems();
}

void MegaClient::onNodesDone()
{
    NodesJob *job = m_nodesJob;
    m_nodesJob = 0;
    setBusy(false);
    if (!job)
        return;
    if (!job->error.isEmpty()) {
        const bool expired = job->error == megaErrorText(-15);
        setStatus(job->error);
        delete job;
        if (expired)
            logout();
        return;
    }
    m_nodes = job->nodes;
    m_backupFolder.clear(); // from here on the list knows it
    delete job;
    m_lastRefresh = QDateTime::currentDateTime();
    m_index.clear();
    m_rootHandle.clear();
    for (int i = 0; i < m_nodes.size(); ++i) {
        m_index.insert(m_nodes.at(i).handle, i);
        if (m_nodes.at(i).type == 2)
            m_rootHandle = m_nodes.at(i).handle;
    }
    if (m_folder.isEmpty() || !m_index.contains(m_folder))
        m_folder = m_rootHandle;
    setStatus(QString());
    buildItems();
    // Keep the "always available" copies fresh while the app is open.
    if ((!m_offline.isEmpty() || cameraUpload()) && (!m_lastDriveSync.isValid() || m_lastDriveSync.secsTo(QDateTime::currentDateTime()) > 600))
        syncDrive();
}

void MegaClient::buildItems()
{
    QList<const MegaNode *> folders, files;
    for (int i = 0; i < m_nodes.size(); ++i) {
        const MegaNode &n = m_nodes.at(i);
        if (n.parent != m_folder)
            continue;
        if (n.type == 1)
            folders << &n;
        else if (n.type == 0)
            files << &n;
    }
    // Folders first, then files, each in the chosen order (simple insertion sort, lists are small).
    const int mode = m_settings.value("list/sort", 0).toInt();
    QList<const MegaNode *> *lists[2] = { &folders, &files };
    for (int l = 0; l < 2; ++l) {
        QList<const MegaNode *> &v = *lists[l];
        for (int i = 1; i < v.size(); ++i)
            for (int j = i; j > 0 && sortsBefore(v.at(j), v.at(j - 1), mode); --j)
                v.swap(j - 1, j);
    }
    m_items.clear();
    for (int l = 0; l < 2; ++l) {
        const QList<const MegaNode *> &v = *lists[l];
        for (int i = 0; i < v.size(); ++i) {
            const MegaNode *n = v.at(i);
            QVariantMap item;
            item["handle"] = n->handle;
            item["title"] = n->name;
            item["folder"] = n->type == 1;
            item["offline"] = bool(m_offline.contains(n->handle));
            const QString when = n->timestamp > 0
                ? QDateTime::fromTime_t(uint(n->timestamp)).toString("yyyy-MM-dd hh:mm") : QString();
            item["description"] = n->type == 1 ? tr("Folder") : sizeText(n->size) + (when.isEmpty() ? QString() : " · " + when);
            m_items.append(item);
        }
    }
    // Files and folders made on the phone's MEGA drive that are not on MEGA yet.
    const QString local = localFolderPath();
    if (!local.isEmpty()) {
        QSet<QString> onMega;
        for (int l = 0; l < 2; ++l)
            for (int i = 0; i < lists[l]->size(); ++i)
                onMega.insert(lists[l]->at(i)->name);
        const QString relBase = local.mid(QString::fromLatin1(kDriveRoot).size() + 1) + "/";
        const QSet<QString> known = driveKnownFiles();
        const QFileInfoList entries = QDir(local).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                                                                QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
        for (int i = 0; i < entries.size(); ++i) {
            const QFileInfo &fi = entries.at(i);
            if (onMega.contains(fi.fileName()) || fi.fileName().endsWith(".part") || fi.fileName().endsWith(".new"))
                continue;
            QVariantMap item;
            item["handle"] = QString();
            item["pending"] = true;
            item["title"] = fi.fileName();
            item["folder"] = fi.isDir();
            item["offline"] = false;
            const bool gone = !fi.isDir() && known.contains(relBase + fi.fileName());
            item["gone"] = gone;
            if (fi.isDir())
                item["description"] = tr("Only on the phone · uploaded at the next sync");
            else if (gone)
                item["description"] = tr("Deleted or moved on MEGA · kept on the phone · tap to upload again");
            else
                item["description"] = tr("Only on the phone · %1 · uploaded at the next sync").arg(sizeText(fi.size()));
            m_items.append(item);
        }
    }
    if (m_items.isEmpty() && !m_busy && m_status.isEmpty())
        setStatus(tr("This folder is empty."));
    emit folderChanged();
}

// The phone copy of the open folder, if it is (inside) an Always available folder.
// Same path rule as DriveSync: names under the Cloud Drive, '/' replaced.
QString MegaClient::localFolderPath() const
{
    QStringList parts;
    bool marked = false;
    QString h = m_folder;
    for (int guard = 0; guard < 100 && m_index.contains(h) && h != m_rootHandle; ++guard) {
        const MegaNode &n = m_nodes.at(m_index.value(h));
        if (n.type != 1)
            return QString();
        if (m_offline.contains(h))
            marked = true;
        QString name = n.name;
        name.replace('/', '_');
        name.replace(QChar(0), '_');
        if (name == "." || name == ".." || name.isEmpty())
            name = "_" + name;
        parts.prepend(name);
        h = n.parent;
    }
    if (!marked || h != m_rootHandle)
        return QString();
    return QString::fromLatin1(kDriveRoot) + "/" + parts.join("/");
}

QString MegaClient::folderTitle() const
{
    if (!m_index.contains(m_folder))
        return tr("CloudBerry");
    return m_nodes.at(m_index.value(m_folder)).name;
}

bool MegaClient::canGoUp() const
{
    if (!m_index.contains(m_folder))
        return false;
    const MegaNode &n = m_nodes.at(m_index.value(m_folder));
    return n.type == 1 || n.type == 4 || n.type == 3;
}

void MegaClient::openFolder(const QString &handle)
{
    if (!m_index.contains(handle) || m_nodes.at(m_index.value(handle)).type == 0)
        return;
    m_folder = handle;
    setStatus(QString());
    buildItems();
}

void MegaClient::goUp()
{
    if (!m_index.contains(m_folder))
        return;
    const MegaNode &n = m_nodes.at(m_index.value(m_folder));
    m_folder = (n.type == 1 && m_index.contains(n.parent)) ? n.parent : m_rootHandle;
    setStatus(QString());
    buildItems();
}

void MegaClient::showRubbish()
{
    for (int i = 0; i < m_nodes.size(); ++i)
        if (m_nodes.at(i).type == 4) {
            openFolder(m_nodes.at(i).handle);
            return;
        }
}

void MegaClient::download(const QString &handle)
{
    downloadMany(QVariantList() << handle);
}

void MegaClient::downloadMany(const QVariantList &handles)
{
    int added = 0;
    for (int i = 0; i < handles.size(); ++i) {
        const QString h = handles.at(i).toString();
        if (!m_index.contains(h) || m_nodes.at(m_index.value(h)).type != 0 || m_downloadQueue.contains(h))
            continue; // folders are skipped
        m_downloadQueue << h;
        ++added;
    }
    if (added == 0) {
        setStatus(tr("Only files can be downloaded (folders are skipped)."));
        return;
    }
    m_queueTotal += added;
    startNextTransfer();
}

void MegaClient::uploadMany(const QVariantList &localPaths)
{
    if (!canUploadHere()) {
        setStatus(tr("Open a folder in your Cloud Drive to upload into it."));
        return;
    }
    int added = 0;
    for (int i = 0; i < localPaths.size(); ++i) {
        QString path = localPaths.at(i).toString();
        if (path.startsWith("file://"))
            path = QUrl(path).toLocalFile();
        if (path.isEmpty() || !QFileInfo(path).isFile())
            continue;
        m_uploadQueue << qMakePair(path, m_folder);
        ++added;
    }
    if (added == 0)
        return;
    m_queueTotal += added;
    startNextTransfer();
}

QString MegaClient::queuePrefix() const
{
    return m_queueTotal > 1 ? QString("(%1/%2) ").arg(m_queueDone + 1).arg(m_queueTotal) : QString();
}

// Stands for the "Phone backup" folder in the upload queue until its handle is known.
static const char *const kBackupTarget = "@backup";
static const char *const kBackupFolder = "Phone backup";

QString MegaClient::uploadBackup(const QVariantList &localPaths)
{
    if (!loggedIn() || m_rootHandle.isEmpty())
        return tr("Sign in to MEGA first and wait for the folder list.");
    int added = 0;
    for (int i = 0; i < localPaths.size(); ++i) {
        const QString path = localPaths.at(i).toString();
        if (!QFileInfo(path).isFile())
            continue;
        m_uploadQueue << qMakePair(path, QString::fromLatin1(kBackupTarget));
        ++added;
    }
    if (added == 0)
        return tr("The backup files are no longer on the phone.");
    m_queueTotal += added;
    startNextTransfer();
    return QString();
}

void MegaClient::startNextTransfer()
{
    if (m_downloadJob || m_uploadJob)
        return;
    if (!m_downloadQueue.isEmpty()) {
        const QString h = m_downloadQueue.takeFirst();
        if (!m_index.contains(h)) {
            ++m_queueDone;
            ++m_queueFailed;
            startNextTransfer();
            return;
        }
        const MegaNode &n = m_nodes.at(m_index.value(h));
        m_downloadJob = new DownloadJob;
        m_downloadJob->session = m_session;
        m_downloadJob->node = n;
        m_downloadJob->path = freeDownloadPath(n.name);
        m_downloading = true;
        m_downloadText = queuePrefix() + tr("Downloading %1…").arg(n.name);
        emit downloadChanged();
        m_progressTimer.start();
        m_downloadWatcher.setFuture(QtConcurrent::run(&MegaClient::runDownload, m_downloadJob));
        return;
    }
    if (!m_uploadQueue.isEmpty()) {
        const QPair<QString, QString> next = m_uploadQueue.takeFirst();
        const QFileInfo fi(next.first);
        m_uploadJob = new UploadJob;
        m_uploadJob->session = m_session;
        m_uploadJob->path = next.first;
        m_uploadJob->target = next.second;
        if (next.second == QString::fromLatin1(kBackupTarget)) {
            m_uploadJob->target = m_backupFolder;
            for (int i = 0; i < m_nodes.size() && m_uploadJob->target.isEmpty(); ++i)
                if (m_nodes.at(i).type == 1 && m_nodes.at(i).parent == m_rootHandle
                        && m_nodes.at(i).name == QString::fromLatin1(kBackupFolder))
                    m_uploadJob->target = m_nodes.at(i).handle;
            if (m_uploadJob->target.isEmpty())
                m_uploadJob->makeIn = m_rootHandle;
        }
        m_uploadJob->name = fi.fileName();
        m_uploadJob->size = fi.size();
        m_downloading = true;
        m_downloadText = queuePrefix() + tr("Uploading %1…").arg(fi.fileName());
        emit downloadChanged();
        m_progressTimer.start();
        m_uploadWatcher.setFuture(QtConcurrent::run(&MegaClient::runUpload, m_uploadJob));
        return;
    }
    // Queue finished.
    m_downloading = false;
    if (m_queueTotal > 1) {
        m_downloadText = m_queueFailed == 0
            ? tr("Done: %1 files.").arg(m_queueTotal)
            : tr("Done: %1 of %2 files, %3 failed (last error: %4).")
                  .arg(m_queueTotal - m_queueFailed).arg(m_queueTotal).arg(m_queueFailed).arg(m_lastError);
    }
    m_queueTotal = m_queueDone = m_queueFailed = 0;
    emit downloadChanged();
}

void MegaClient::cancelDownload()
{
    const int dropped = m_downloadQueue.size() + m_uploadQueue.size();
    m_downloadQueue.clear();
    m_uploadQueue.clear();
    m_queueTotal -= dropped;
    if (m_downloadJob)
        m_downloadJob->cancel = 1;
    if (m_uploadJob)
        m_uploadJob->cancel = 1;
}

void MegaClient::runUpload(UploadJob *job)
{
    if (!job->makeIn.isEmpty()) {
        job->error = megaCreateFolder(job->session, job->makeIn, QString::fromLatin1(kBackupFolder), &job->target);
        if (!job->error.isEmpty())
            return;
    }
    job->error = megaUpload(job->session, job->path, job->target, &job->progress, &job->cancel, &job->handle);
}

bool MegaClient::canUploadHere() const
{
    // Only inside the Cloud Drive (not the Rubbish bin or Inbox).
    QString h = m_folder;
    for (int guard = 0; guard < 100 && m_index.contains(h); ++guard) {
        const MegaNode &n = m_nodes.at(m_index.value(h));
        if (n.type == 2)
            return true;
        if (n.type != 1)
            return false;
        h = n.parent;
    }
    return false;
}

void MegaClient::upload(const QString &localPath)
{
    uploadMany(QVariantList() << localPath);
}

void MegaClient::onUploadDone()
{
    m_progressTimer.stop();
    UploadJob *job = m_uploadJob;
    m_uploadJob = 0;
    if (!job)
        return;
    if (!job->makeIn.isEmpty() && !job->target.isEmpty())
        m_backupFolder = job->target;
    ++m_queueDone;
    if (job->error.isEmpty()) {
        m_downloadText = tr("Uploaded: %1").arg(job->name);
    } else {
        ++m_queueFailed;
        m_lastError = job->error;
        m_downloadText = job->error;
    }
    delete job;
    emit downloadChanged();
    const bool more = !m_downloadQueue.isEmpty() || !m_uploadQueue.isEmpty();
    startNextTransfer();
    if (!more)
        refresh();
}

void MegaClient::onLoginTick()
{
    const int tries = megaHashcashProgress();
    if (tries >= 0) {
        int level = -1, round = 0;
        megaHashcashInfo(&level, &round);
        setStatus(tr("MEGA asked for an anti-abuse check (round %1, level %2). The phone is solving it, this can take a few minutes… (%3 tries)")
                      .arg(round).arg(level).arg(tries));
    }
}

void MegaClient::onProgressTick()
{
    if (m_uploadJob) {
        const qint64 doneKb = int(m_uploadJob->progress);
        const qint64 total = m_uploadJob->size;
        QString t = queuePrefix() + tr("Uploading %1: %2").arg(m_uploadJob->name, sizeText(doneKb * 1024));
        if (total > 0)
            t += tr(" of %1 (%2%)").arg(sizeText(total)).arg(int(doneKb * 1024 * 100 / total));
        m_downloadText = t;
        emit downloadChanged();
        return;
    }
    if (!m_downloadJob)
        return;
    const qint64 doneKb = int(m_downloadJob->progress);
    const qint64 total = m_downloadJob->node.size;
    QString t = queuePrefix() + tr("Downloading %1: %2").arg(m_downloadJob->node.name, sizeText(doneKb * 1024));
    if (total > 0)
        t += tr(" of %1 (%2%)").arg(sizeText(total)).arg(int(doneKb * 1024 * 100 / total));
    m_downloadText = t;
    emit downloadChanged();
}

void MegaClient::onDownloadDone()
{
    m_progressTimer.stop();
    DownloadJob *job = m_downloadJob;
    m_downloadJob = 0;
    if (!job)
        return;
    ++m_queueDone;
    if (job->error.isEmpty()) {
        m_downloadText = tr("Saved to Downloads: %1").arg(QFileInfo(job->path).fileName());
        m_lastDownload = job->path;
        emit downloaded(job->path);
    } else {
        ++m_queueFailed;
        m_lastError = job->error;
        m_downloadText = job->error;
    }
    delete job;
    emit downloadChanged();
    startNextTransfer();
}

// ---- Move / Rubbish bin ----

bool MegaClient::isInside(const QString &handle, const QString &ancestor) const
{
    QString h = handle;
    for (int guard = 0; guard < 200 && m_index.contains(h); ++guard) {
        if (h == ancestor)
            return true;
        h = m_nodes.at(m_index.value(h)).parent;
    }
    return false;
}

bool MegaClient::inRubbish() const
{
    for (int i = 0; i < m_nodes.size(); ++i)
        if (m_nodes.at(i).type == 4)
            return isInside(m_folder, m_nodes.at(i).handle);
    return false;
}

bool MegaClient::canMoveHere() const
{
    if (m_moveSet.isEmpty() || m_opJob || !m_index.contains(m_folder))
        return false;
    const int t = m_nodes.at(m_index.value(m_folder)).type;
    if (t != 1 && t != 2 && t != 4)
        return false;
    for (int i = 0; i < m_moveSet.size(); ++i) {
        if (isInside(m_folder, m_moveSet.at(i)))
            return false; // into itself or below itself
        if (m_index.contains(m_moveSet.at(i)) && m_nodes.at(m_index.value(m_moveSet.at(i))).parent == m_folder)
            return false; // already here
    }
    return true;
}

void MegaClient::startMove(const QVariantList &handles)
{
    m_moveSet.clear();
    for (int i = 0; i < handles.size(); ++i)
        if (m_index.contains(handles.at(i).toString()))
            m_moveSet << handles.at(i).toString();
    setStatus(QString()); // the page itself says what to do next
    emit moveChanged();
}

void MegaClient::cancelMove()
{
    m_moveSet.clear();
    setStatus(QString());
    emit moveChanged();
}

void MegaClient::moveHere()
{
    if (!canMoveHere())
        return;
    const QStringList handles = m_moveSet;
    m_moveSet.clear();
    emit moveChanged();
    startOp(handles, m_folder, "move");
}

void MegaClient::trashItems(const QVariantList &handles)
{
    QString rubbish;
    for (int i = 0; i < m_nodes.size(); ++i)
        if (m_nodes.at(i).type == 4)
            rubbish = m_nodes.at(i).handle;
    if (rubbish.isEmpty() || inRubbish())
        return;
    QStringList list;
    for (int i = 0; i < handles.size(); ++i)
        if (m_index.contains(handles.at(i).toString()))
            list << handles.at(i).toString();
    if (list.isEmpty())
        return;
    startOp(list, rubbish, "trash");
    if (m_opJob && m_opJob->what == "trash")
        for (int i = 0; i < list.size(); ++i)
            m_opJob->nodes << m_nodes.at(m_index.value(list.at(i)));
}

void MegaClient::restoreItems(const QVariantList &handles)
{
    QString rubbish;
    for (int i = 0; i < m_nodes.size(); ++i)
        if (m_nodes.at(i).type == 4)
            rubbish = m_nodes.at(i).handle;
    if (rubbish.isEmpty() || m_rootHandle.isEmpty() || m_opJob)
        return;
    bb::data::JsonDataAccess jda;
    QStringList list, targets;
    QList<MegaNode> nodes;
    for (int i = 0; i < handles.size(); ++i) {
        const QString h = handles.at(i).toString();
        if (!m_index.contains(h) || h == rubbish || !isInside(h, rubbish))
            continue;
        const MegaNode &n = m_nodes.at(m_index.value(h));
        // Where it was (set by us or by MEGA's own apps); the Cloud Drive if that folder is gone.
        QString to = n.attrJson.isEmpty() ? QString() : jda.loadFromBuffer(n.attrJson).toMap().value("rr").toString();
        if (to.isEmpty() || !m_index.contains(to) || isInside(to, rubbish) || !isInside(to, m_rootHandle))
            to = m_rootHandle;
        list << h;
        targets << to;
        nodes << n;
    }
    if (list.isEmpty())
        return;
    startOp(list, QString(), "restore");
    if (m_opJob && m_opJob->what == "restore") {
        m_opJob->targets = targets;
        m_opJob->nodes = nodes;
    }
}

void MegaClient::runOp(OpJob *job)
{
    job->done = 0;
    if (job->what == "link") {
        job->error = megaExportLink(job->session, job->node, &job->link);
        return;
    }
    if (job->what == "unlink") {
        job->error = megaRemoveLink(job->session, job->node.handle);
        return;
    }
    if (job->what == "rename") {
        job->error = megaRename(job->session, job->node, job->target);
        return;
    }
    if (job->what == "mkdir") {
        job->error = megaCreateFolder(job->session, job->target, job->handles.value(0), &job->link);
        return;
    }
    for (int i = 0; i < job->handles.size(); ++i) {
        // Remember the folder, so "Restore" (here and in MEGA's own apps) knows where it goes back.
        if (job->what == "trash" && i < job->nodes.size()
                && !megaSetAttr(job->session, job->nodes.at(i), "rr", job->nodes.at(i).parent).isEmpty())
            megaLog("trash: restore folder not noted for an item");
        const QString target = job->what == "restore" ? job->targets.value(i) : job->target;
        const QString err = megaMove(job->session, job->handles.at(i), target);
        if (!err.isEmpty()) {
            job->error = err;
            return;
        }
        ++job->done;
    }
}

void MegaClient::startOp(const QStringList &handles, const QString &target, const QString &what, const MegaNode *node)
{
    if (m_opJob)
        return;
    m_opJob = new OpJob;
    m_opJob->session = m_session;
    m_opJob->handles = handles;
    m_opJob->target = target;
    m_opJob->what = what;
    m_opJob->done = 0;
    if (node)
        m_opJob->node = *node;
    setBusy(true);
    if (what == "mkdir")
        setStatus(tr("Making the folder…"));
    else if (what == "rename")
        setStatus(tr("Renaming…"));
    else if (what == "link" || what == "unlink")
        setStatus(what == "link" ? tr("Making a link…") : tr("Turning the link off…"));
    else
        setStatus(what == "trash" ? tr("Moving %1 items to the Rubbish bin…").arg(handles.size())
                  : what == "restore" ? tr("Restoring %1 items…").arg(handles.size())
                                      : tr("Moving %1 items…").arg(handles.size()));
    megaLog(QString("%1: %2 items").arg(what).arg(handles.size()));
    m_opWatcher.setFuture(QtConcurrent::run(&MegaClient::runOp, m_opJob));
}

void MegaClient::copyLink(const QString &handle)
{
    if (m_opJob || !m_index.contains(handle) || m_nodes.at(m_index.value(handle)).type != 0)
        return;
    m_shareLink = false;
    startOp(QStringList() << handle, QString(), "link", &m_nodes.at(m_index.value(handle)));
}

void MegaClient::shareLink(const QString &handle)
{
    if (m_opJob || !m_index.contains(handle) || m_nodes.at(m_index.value(handle)).type != 0)
        return;
    m_shareLink = true;
    startOp(QStringList() << handle, QString(), "link", &m_nodes.at(m_index.value(handle)));
}

void MegaClient::removeLink(const QString &handle)
{
    if (m_opJob || !m_index.contains(handle))
        return;
    startOp(QStringList() << handle, QString(), "unlink", &m_nodes.at(m_index.value(handle)));
}

QString MegaClient::renameItem(const QString &handle, const QString &name)
{
    const QString n = name.trimmed();
    if (m_opJob || m_busy)
        return tr("Wait until the current task has finished.");
    if (!m_index.contains(handle))
        return tr("This item is not on MEGA yet.");
    const MegaNode &node = m_nodes.at(m_index.value(handle));
    if (node.type != 0 && node.type != 1)
        return tr("This item cannot be renamed.");
    // The phone copies are matched by name; renaming under them would look like a delete.
    if (!localFolderPath().isEmpty() || m_offline.contains(handle))
        return tr("Turn \"Always available\" off for this item or its folder first, then rename it.");
    if (n == node.name)
        return QString();
    if (n.isEmpty() || n == "." || n == ".." || n.contains('/') || n.contains('\\'))
        return tr("Type a name without / or \\.");
    for (int i = 0; i < m_nodes.size(); ++i)
        if (m_nodes.at(i).parent == node.parent && m_nodes.at(i).handle != handle
                && m_nodes.at(i).name.compare(n, Qt::CaseInsensitive) == 0)
            return tr("\"%1\" is already here.").arg(n);
    startOp(QStringList() << handle, n, "rename", &node);
    return QString();
}

QString MegaClient::newFolder(const QString &name)
{
    const QString n = name.trimmed();
    if (m_opJob || m_busy)
        return tr("Wait until the current task has finished.");
    if (!canUploadHere())
        return tr("Folders can only be made in the Cloud Drive.");
    if (n.isEmpty() || n == "." || n == ".." || n.contains('/') || n.contains('\\'))
        return tr("Type a name without / or \\.");
    for (int i = 0; i < m_nodes.size(); ++i)
        if (m_nodes.at(i).parent == m_folder && m_nodes.at(i).name.compare(n, Qt::CaseInsensitive) == 0)
            return tr("\"%1\" is already here.").arg(n);
    startOp(QStringList() << n, m_folder, "mkdir");
    return QString();
}

void MegaClient::onOpDone()
{
    OpJob *job = m_opJob;
    m_opJob = 0;
    setBusy(false);
    if (!job)
        return;
    if (job->what == "link" || job->what == "unlink") {
        if (!job->error.isEmpty()) {
            setStatus(job->error);
        } else if (job->what == "link" && !m_shareLink) {
            bb::system::Clipboard clipboard;
            clipboard.clear();
            clipboard.insert("text/plain", job->link.toUtf8());
            setStatus(tr("Link copied. Anyone who has it can download \"%1\" until you turn the link off.").arg(job->node.name));
        } else if (job->what == "link") {
            setStatus(tr("Anyone who has the link can download \"%1\" until you turn the link off.").arg(job->node.name));
            bb::cascades::Invocation *share = bb::cascades::Invocation::create(
                bb::cascades::InvokeQuery::create().parent(this).mimeType("text/plain").data(job->link.toUtf8()));
            share->setParent(this);
            connect(share, SIGNAL(armed()), this, SLOT(onShareArmed()));
            connect(share, SIGNAL(finished()), share, SLOT(deleteLater()));
        } else {
            setStatus(tr("The link to \"%1\" no longer works.").arg(job->node.name));
        }
        delete job;
        return;
    }
    if (job->what == "rename") {
        setStatus(job->error.isEmpty() ? tr("Renamed to \"%1\".").arg(job->target)
                                       : tr("Could not rename: %1").arg(job->error));
        delete job;
        refresh();
        return;
    }
    if (job->what == "mkdir") {
        setStatus(job->error.isEmpty() ? tr("Folder \"%1\" made.").arg(job->handles.value(0))
                                       : tr("Could not make the folder: %1").arg(job->error));
        delete job;
        refresh();
        return;
    }
    if (job->error.isEmpty())
        setStatus(job->what == "trash" ? tr("%1 items moved to the Rubbish bin.").arg(job->done)
                  : job->what == "restore" ? tr("%1 items restored to where they were.").arg(job->done)
                                           : tr("%1 items moved.").arg(job->done));
    else
        setStatus(tr("Stopped after %1 of %2 items: %3").arg(job->done).arg(job->handles.size()).arg(job->error));
    delete job;
    emit moveChanged();
    refresh();
}

void MegaClient::onShareArmed()
{
    bb::cascades::Invocation *share = qobject_cast<bb::cascades::Invocation *>(sender());
    if (share)
        share->trigger("bb.action.SHARE");
}

// ---- Files from and to other apps ----

void MegaClient::onInvoked(const bb::system::InvokeRequest &request)
{
    if (request.action() != "bb.action.SHARE")
        return;
    QStringList paths;
    if (request.mimeType().startsWith("filelist/")) {
        // Several files: a JSON list, each item with its uri.
        bb::data::JsonDataAccess json;
        const QVariantList list = json.loadFromBuffer(request.data()).toList();
        for (int i = 0; i < list.size(); ++i) {
            const QVariant &item = list.at(i);
            const QString uri = item.type() == QVariant::Map ? item.toMap().value("uri").toString() : item.toString();
            paths << (uri.startsWith("file://") ? QUrl::fromPercentEncoding(uri.mid(7).toUtf8()) : uri);
        }
    } else {
        paths << request.uri().toLocalFile();
    }
    int added = 0;
    for (int i = 0; i < paths.size(); ++i) {
        if (paths.at(i).isEmpty() || !QFileInfo(paths.at(i)).isFile())
            continue;
        ++added;
        if (!m_shared.contains(paths.at(i)))
            m_shared << paths.at(i);
    }
    megaLog(QString("share menu: %1, %2 of %3 files usable").arg(request.mimeType()).arg(added).arg(paths.size()));
    if (added == 0)
        setStatus(tr("The other app sent nothing that CloudBerry can upload."));
    emit sharedChanged();
}

QString MegaClient::sharedText() const
{
    if (m_shared.isEmpty())
        return QString();
    return m_shared.size() == 1 ? QFileInfo(m_shared.first()).fileName() : tr("%1 files").arg(m_shared.size());
}

void MegaClient::uploadShared()
{
    if (m_shared.isEmpty() || !canUploadHere())
        return;
    QVariantList paths;
    for (int i = 0; i < m_shared.size(); ++i)
        paths << m_shared.at(i);
    dropShared();
    uploadMany(paths);
}

void MegaClient::dropShared()
{
    m_shared.clear();
    emit sharedChanged();
}

void MegaClient::openLast()
{
    if (m_lastDownload.isEmpty())
        return;
    bb::system::InvokeRequest request;
    request.setAction("bb.action.OPEN");
    request.setUri(QUrl::fromLocalFile(m_lastDownload)); // the system finds the type and the app
    bb::system::InvokeTargetReply *reply = m_invoke->invoke(request);
    if (reply) {
        reply->setParent(this);
        connect(reply, SIGNAL(finished()), this, SLOT(onOpenAnswered()));
    }
}

void MegaClient::onOpenAnswered()
{
    bb::system::InvokeTargetReply *reply = qobject_cast<bb::system::InvokeTargetReply *>(sender());
    if (!reply)
        return;
    if (reply->error() != bb::system::InvokeReplyError::None) {
        megaLog(QString("open file: error %1").arg(int(reply->error())));
        setStatus(tr("No app on the phone opens this file. It is in Downloads."));
    }
    reply->deleteLater();
}

// ---- "Always available" drive ----

bool MegaClient::driveRegistered() const
{
    return ::driveRegistered();
}

void MegaClient::setOffline(const QVariantList &handles, bool on)
{
    for (int i = 0; i < handles.size(); ++i) {
        const QString h = handles.at(i).toString();
        if (on && !m_offline.contains(h) && m_index.contains(h) && m_nodes.at(m_index.value(h)).type <= 1)
            m_offline << h;
        else if (!on)
            m_offline.removeAll(h);
    }
    m_settings.setValue("drive/offline", m_offline);
    m_settings.sync();
    updateBackground();
    megaLog(QString("always available: %1 items").arg(m_offline.size()));
    buildItems();
    emit driveChanged();
    if (on) {
        if (!::driveRegistered())
            showDrive(true);
        syncDrive();
    } else {
        m_driveStatus = tr("Unmarked. Copies already on the phone stay in the MEGA drive; delete them in the File Manager if you no longer need them.");
        emit driveChanged();
    }
}

QVariantList MegaClient::offlineItems() const
{
    QVariantList out;
    for (int i = 0; i < m_offline.size(); ++i) {
        QVariantMap item;
        item["handle"] = m_offline.at(i);
        if (m_index.contains(m_offline.at(i))) {
            const MegaNode &n = m_nodes.at(m_index.value(m_offline.at(i)));
            item["title"] = n.name;
            item["description"] = n.type == 1 ? tr("Folder and everything in it") : sizeText(n.size);
        } else {
            item["title"] = tr("(not found on MEGA)");
            item["description"] = m_offline.at(i);
        }
        out << item;
    }
    return out;
}

void MegaClient::restoreDrive()
{
    if (driveRestore())
        emit driveChanged();
}

void MegaClient::showDrive(bool on)
{
    const QString err = on ? ::driveRegister() : ::driveUnregister();
    if (err.isEmpty())
        m_driveStatus = on ? tr("The copies are in the File Manager: MEGA offline.") : tr("MEGA offline was removed from the File Manager (the copies stay on the phone).");
    else
        m_driveStatus = err;
    emit driveChanged();
}

void MegaClient::runDrive(DriveJob *job)
{
    driveRun(job);
}

void MegaClient::syncDrive()
{
    if (m_driveJob || m_session.sid.isEmpty())
        return;
    m_settings.sync();
    m_driveJob = driveJobFromSettings(m_settings);
    if (!m_driveJob)
        return;
    m_driveStatus = tr("Syncing the always available items…");
    if (m_driveJob->camera)
        m_driveStatus = tr("Syncing…");
    m_driveTimer.start();
    m_driveProgress.start();
    emit driveChanged();
    m_driveWatcher.setFuture(QtConcurrent::run(&MegaClient::runDrive, m_driveJob));
}

void MegaClient::uploadAgain(const QString &name)
{
    const QString local = localFolderPath();
    if (local.isEmpty() || name.contains('/'))
        return;
    const QString rel = local.mid(QString::fromLatin1(kDriveRoot).size() + 1) + "/" + name;
    if (!driveForget(rel)) {
        m_driveStatus = tr("A sync is running. Try again when it has finished.");
        setStatus(m_driveStatus);
        emit driveChanged();
        return;
    }
    setStatus(tr("Uploading \"%1\" again…").arg(name));
    syncDrive();
}

void MegaClient::onDriveTick()
{
    if (!m_driveJob)
        return;
    const QString name = m_driveJob->currentName();
    m_driveStatus = name.isEmpty() ? tr("Syncing the always available items…")
                                   : tr("Syncing: %1 (%2)").arg(name, sizeText(qint64(int(m_driveJob->progress)) * 1024));
    emit driveChanged();
}

void MegaClient::onDriveDone()
{
    m_driveProgress.stop();
    DriveJob *job = m_driveJob;
    m_driveJob = 0;
    if (!job)
        return;
    m_lastDriveSync = QDateTime::currentDateTime();
    const QString when = m_lastDriveSync.toString("hh:mm");
    m_driveStatus = job->error.isEmpty() ? tr("Synced at %1: %2").arg(when, job->summary())
                                         : tr("Sync failed at %1: %2").arg(when, job->error);
    delete job;
    emit driveChanged();
    refresh(); // new folders and versions too, not only counted uploads
}

// ---- Background sync and camera upload ----

bool MegaClient::cameraUpload() const
{
    return m_settings.value("camera/on", false).toBool();
}

void MegaClient::setCameraUpload(bool on)
{
    if (on == cameraUpload())
        return;
    m_settings.setValue("camera/on", on);
    if (on) // only pictures taken from now on
        m_settings.setValue("camera/since", qint64(QDateTime::currentDateTime().toTime_t()));
    m_settings.sync();
    megaLog(on ? "camera upload: on" : "camera upload: off");
    m_driveStatus = on ? tr("New camera pictures will be uploaded to \"%1\" on MEGA.").arg(QString::fromLatin1(kCameraFolder))
                       : tr("Camera upload is off.");
    emit driveChanged();
    updateBackground();
}

int MegaClient::backgroundMinutes() const
{
    return m_settings.value("background/minutes", 30).toInt();
}

QString MegaClient::backgroundLast() const
{
    const_cast<QSettings &>(m_settings).sync();
    return m_settings.value("background/last").toString();
}

void MegaClient::updateBackground()
{
    const bool needed = !m_session.sid.isEmpty() && (!m_offline.isEmpty() || cameraUpload());
    m_background->ensure(needed ? backgroundMinutes() : 0);
}

void MegaClient::nextBackgroundInterval()
{
    const int now = backgroundMinutes();
    m_settings.setValue("background/minutes", now == 30 ? 60 : now == 60 ? 0 : now == 0 ? 15 : 30);
    m_settings.sync();
    emit driveChanged();
    const bool needed = !m_session.sid.isEmpty() && (!m_offline.isEmpty() || cameraUpload());
    m_background->apply(needed ? backgroundMinutes() : 0);
}

void MegaClient::tryBackgroundNow()
{
    m_background->tryNow();
}

void MegaClient::onBackgroundMessage(const QString &line)
{
    m_driveStatus = line;
    emit driveChanged();
}
