// SPDX-License-Identifier: MIT
#include "MegaClient.h"

#include <QCoreApplication>
#include <QDateTime>
#include <bb/system/Clipboard>
#include <QDir>
#include <QFileInfo>
#include <QtCore/QtConcurrentRun>

static const char *kDownloadDir = "/accounts/1000/shared/downloads";

static QString sizeText(qint64 bytes)
{
    if (bytes < 1024)
        return QObject::tr("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QObject::tr("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    if (bytes < qint64(1024) * 1024 * 1024)
        return QObject::tr("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
    return QObject::tr("%1 GB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

MegaClient::MegaClient(QObject *parent)
    : QObject(parent)
    , m_busy(false)
    , m_loginJob(0)
    , m_nodesJob(0)
    , m_downloadJob(0)
    , m_downloading(false)
    , m_logSerial(-1)
{
    connect(&m_logTimer, SIGNAL(timeout()), this, SLOT(onLogTick()));
    m_logTimer.start(1000);
    megaLog(QString("CloudBerry %1 started").arg(QCoreApplication::applicationVersion()));
    connect(&m_loginWatcher, SIGNAL(finished()), this, SLOT(onLoginDone()));
    connect(&m_nodesWatcher, SIGNAL(finished()), this, SLOT(onNodesDone()));
    connect(&m_downloadWatcher, SIGNAL(finished()), this, SLOT(onDownloadDone()));
    connect(&m_progressTimer, SIGNAL(timeout()), this, SLOT(onProgressTick()));
    m_progressTimer.setInterval(500);
    connect(&m_loginTimer, SIGNAL(timeout()), this, SLOT(onLoginTick()));
    m_loginTimer.setInterval(1000);

    // The session (sid + master key) stays in the app's private settings so the
    // password is never stored; Sign out removes it.
    m_session.sid = m_settings.value("session/sid").toString();
    m_session.masterKey = QByteArray::fromBase64(m_settings.value("session/key").toByteArray());
    m_session.userHandle = m_settings.value("session/user").toString();
    if (loggedIn())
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
    return clipboard.insert("text/plain", megaLogText().toUtf8());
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
    job->error = megaLogin(job->email, job->password, &job->session);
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
    m_settings.setValue("session/email", email.trimmed());
    setBusy(true);
    setStatus(tr("Signing in… (the password key takes a few seconds)"));
    m_loginTimer.start();
    m_loginWatcher.setFuture(QtConcurrent::run(&MegaClient::runLogin, m_loginJob));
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
        setStatus(job->error);
        delete job;
        return;
    }
    m_session = job->session;
    delete job;
    saveSession();
    emit sessionChanged();
    refresh();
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
    delete job;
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
    // Names in alphabetical order, folders first (simple insertion sort, lists are small).
    QList<const MegaNode *> *lists[2] = { &folders, &files };
    for (int l = 0; l < 2; ++l) {
        QList<const MegaNode *> &v = *lists[l];
        for (int i = 1; i < v.size(); ++i)
            for (int j = i; j > 0 && QString::localeAwareCompare(v.at(j - 1)->name, v.at(j)->name) > 0; --j)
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
            const QString when = n->timestamp > 0
                ? QDateTime::fromTime_t(uint(n->timestamp)).toString("yyyy-MM-dd hh:mm") : QString();
            item["description"] = n->type == 1 ? tr("Folder") : sizeText(n->size) + (when.isEmpty() ? QString() : " · " + when);
            m_items.append(item);
        }
    }
    if (m_items.isEmpty() && !m_busy && m_status.isEmpty())
        setStatus(tr("This folder is empty."));
    emit folderChanged();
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

QString MegaClient::uniquePath(const QString &name) const
{
    QString safe = name;
    safe.replace('/', '_');
    QDir().mkpath(QString::fromLatin1(kDownloadDir));
    const QString dir = QString::fromLatin1(kDownloadDir) + "/";
    if (!QFileInfo(dir + safe).exists())
        return dir + safe;
    const QFileInfo fi(safe);
    const QString base = fi.completeBaseName();
    const QString ext = fi.suffix().isEmpty() ? QString() : "." + fi.suffix();
    for (int i = 1; i < 1000; ++i) {
        const QString p = dir + QString("%1 (%2)%3").arg(base).arg(i).arg(ext);
        if (!QFileInfo(p).exists())
            return p;
    }
    return dir + safe;
}

void MegaClient::download(const QString &handle)
{
    if (m_downloadJob || !m_index.contains(handle))
        return;
    const MegaNode &n = m_nodes.at(m_index.value(handle));
    if (n.type != 0)
        return;
    m_downloadJob = new DownloadJob;
    m_downloadJob->session = m_session;
    m_downloadJob->node = n;
    m_downloadJob->path = uniquePath(n.name);
    m_downloading = true;
    m_downloadText = tr("Downloading %1…").arg(n.name);
    emit downloadChanged();
    m_progressTimer.start();
    m_downloadWatcher.setFuture(QtConcurrent::run(&MegaClient::runDownload, m_downloadJob));
}

void MegaClient::cancelDownload()
{
    if (m_downloadJob)
        m_downloadJob->cancel = 1;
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
    if (!m_downloadJob)
        return;
    const qint64 doneKb = int(m_downloadJob->progress);
    const qint64 total = m_downloadJob->node.size;
    QString t = tr("Downloading %1: %2").arg(m_downloadJob->node.name, sizeText(doneKb * 1024));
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
    m_downloading = false;
    if (!job)
        return;
    if (job->error.isEmpty()) {
        m_downloadText = tr("Saved to Downloads: %1").arg(QFileInfo(job->path).fileName());
        emit downloaded(job->path);
    } else {
        m_downloadText = job->error;
    }
    delete job;
    emit downloadChanged();
}
