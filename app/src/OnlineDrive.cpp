// SPDX-License-Identifier: MIT
#include "OnlineDrive.h"
#include "AppleCrypto.h"
#include "BackgroundTimer.h"
#include "DavServer.h"
#include "DriveSync.h"
#include "FileSource.h"
#include "MegaApi.h"

#include <QTimer>
#include <QtCore/QtConcurrentRun>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>

#include <unistd.h>

static const char *const kOldService = "old"; // work(): start again, with the new service
static const int kMinutes = 30; // the timer only matters after a restart of the phone

OnlineDrive::OnlineDrive(QObject *parent)
    : QObject(parent), m_invoke(new bb::system::InvokeManager(this))
    , m_timer(new BackgroundTimer("com.github.akosjuhaszme.cloudberry.files.timer", kFilesTarget, "files/timerFor", this))
    , m_task(Resume), m_on(m_settings.value("files/on").toBool()), m_busy(false), m_replaced(false)
    , m_accounts(filesAccounts())
{
    connect(&m_watcher, SIGNAL(finished()), this, SLOT(onDone()));
    if (m_on) // after the other timer request of this app (MegaClient)
        QTimer::singleShot(8000, this, SLOT(resume()));
}

// Runs on a worker thread.
QString OnlineDrive::work(int task, const QByteArray &secret)
{
    if (task == TurnOff) {
        const QString error = filesUnregister();
        DavServer::ask(kFilesPort, secret, "QUIT");
        return error;
    }
    bool up = false;
    for (int i = 0; i < 40 && !up; ++i) {
        up = DavServer::ask(kFilesPort, secret, "OPTIONS");
        if (!up)
            usleep(500 * 1000);
    }
    if (!up)
        return tr("The background service did not start.");
    if (DavServer::endOld(kFilesPort, secret))
        return QString::fromLatin1(kOldService);
    if (task == Resume && filesRegistered())
        return QString();
    driveRestore(); // before the entry "MEGA" takes the old place of the copies
    return filesRegister(secret, true); // the client keeps a drive broken whose server it did not find
}

void OnlineDrive::startService()
{
    bb::system::InvokeRequest request;
    request.setTarget(QString::fromLatin1(kFilesTarget));
    request.setAction("bb.action.system.TIMER_FIRED");
    request.setMimeType("application/vnd.blackberry.system.event.TIMER_FIRED");
    bb::system::InvokeTargetReply *reply = m_invoke->invoke(request);
    if (reply)
        connect(reply, SIGNAL(finished()), reply, SLOT(deleteLater()));
}

void OnlineDrive::start(Task task)
{
    m_task = task;
    m_busy = true;
    if (task != TurnOff)
        startService();
    m_watcher.setFuture(QtConcurrent::run(&OnlineDrive::work, int(task), m_settings.value("files/secret").toByteArray()));
    emit changed();
}

void OnlineDrive::resume()
{
    if (!m_on || m_busy)
        return;
    m_timer->ensure(kMinutes);
    start(Resume);
}

// Each signed-in cloud has an entry: follow a sign-in or sign-out in the app.
void OnlineDrive::refresh()
{
    const QStringList now = filesAccounts();
    if (m_busy || now == m_accounts)
        return;
    m_accounts = now;
    if (m_on)
        start(Resume);
}

void OnlineDrive::setOn(bool on)
{
    if (m_busy || on == m_on)
        return;
    if (on && filesAccounts().isEmpty()) {
        m_status = tr("Sign in to a cloud first.");
        emit changed();
        return;
    }
    if (on) {
        const std::string random = randomBytes(16);
        if (random.empty()) {
            m_status = tr("The phone gave no random numbers.");
            emit changed();
            return;
        }
        m_settings.setValue("files/secret", QByteArray(random.data(), int(random.size())).toHex());
    }
    m_on = on;
    m_settings.setValue("files/on", on);
    m_settings.sync();
    m_status = on ? tr("Adding the clouds…") : tr("Removing the clouds…");
    start(on ? TurnOn : TurnOff);
}

void OnlineDrive::onDone()
{
    QString error = m_watcher.result();
    m_busy = false;
    if (error == QLatin1String(kOldService)) {
        if (!m_replaced) {
            m_replaced = true;
            start(m_task);
            return;
        }
        error = tr("The background service of the previous version is still running. Restart the phone.");
    }
    if (!error.isEmpty())
        megaLog("online drive: " + error);
    if (m_task == TurnOn && !error.isEmpty()) {
        // Not half on: the service ends, and the timer never comes.
        DavServer::ask(kFilesPort, m_settings.value("files/secret").toByteArray(), "QUIT");
        m_on = false;
        m_settings.setValue("files/on", false);
        m_settings.sync();
        m_status = error;
    } else if (m_task == TurnOn) {
        m_timer->apply(kMinutes);
        m_status = tr("Done. Close the File Manager if it is open, then open it again: %1.").arg(filesAccounts().join(", "));
        megaLog("online drive: on");
    } else if (m_task == TurnOff) {
        m_timer->apply(0);
        m_status = error.isEmpty() ? tr("Removed from the File Manager.") : error;
        megaLog("online drive: off");
    } else {
        m_status = error;
    }
    emit changed();
    refresh();
}

QString OnlineDrive::logText() const
{
    return davLogText();
}
