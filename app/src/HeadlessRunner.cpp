// SPDX-License-Identifier: MIT
#include "HeadlessRunner.h"
#include "DavServer.h"
#include "FileSource.h"
#include "MemoryLimit.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSettings>
#include <QTimer>
#include <QtCore/QtConcurrentRun>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <unistd.h>

static const int kStopSeconds = 70;   // ask the transfer to stop (running time)
static const int kKillSeconds = 85;   // a connection that hangs cannot be interrupted
static const int kTick = 2;           // seconds
static const int kPause = 30;         // a longer gap between two ticks: the phone had stopped this program
static const int kMaxPauses = 5;

// While the phone sleeps it may stop this program in the middle of a sync until the
// next start of the timer, which then only wakes this process. Wall-clock limits would
// then end it at once and both runs would be lost, so only running time is counted,
// and a sync that was paused is stopped and started again with fresh connections.
HeadlessRunner::HeadlessRunner(QObject *parent)
    : QObject(parent), m_job(0), m_lastTick(QDateTime::currentDateTime()), m_ran(0), m_pauses(0), m_restart(false)
{
    connect(&m_watcher, SIGNAL(finished()), this, SLOT(onDone()));
    QTimer::singleShot(0, this, SLOT(start()));
    QTimer *tick = new QTimer(this);
    connect(tick, SIGNAL(timeout()), this, SLOT(onTick()));
    tick->start(kTick * 1000);
}

static void runJob(DriveJob *job)
{
    driveRun(job);
}

// After an update of the app the service of the old version still runs until someone ends
// it. The new one puts the entries right by itself; if this start fails, its timer starts it.
static void updateFilesService(const QSettings &settings, QObject *parent)
{
    if (!settings.value("files/on").toBool()
        || !DavServer::endOld(kFilesPort, settings.value("files/secret").toByteArray()))
        return;
    bb::system::InvokeRequest request;
    request.setTarget(QString::fromLatin1(kFilesTarget));
    request.setAction("bb.action.system.TIMER_FIRED");
    request.setMimeType("application/vnd.blackberry.system.event.TIMER_FIRED");
    (new bb::system::InvokeManager(parent))->invoke(request);
}

void HeadlessRunner::start()
{
    QSettings settings;
    settings.setValue("background/memory", memoryLimitText()); // the app writes it in its log
    driveRestore(); // after a restart of the phone
    updateFilesService(settings, this);
    m_job = driveJobFromSettings(settings);
    if (!m_job) {
        finish(QObject::tr("nothing to do (signed out, or nothing marked)"));
        return;
    }
    m_job->maxBytes = 25 * 1024 * 1024; // larger files wait for the open app
    m_watcher.setFuture(QtConcurrent::run(&runJob, m_job));
}

void HeadlessRunner::onTick()
{
    const QDateTime now = QDateTime::currentDateTime();
    const int gap = m_lastTick.secsTo(now);
    m_lastTick = now;
    if ((gap > kPause || gap < 0) && m_pauses < kMaxPauses) {
        ++m_pauses;
        m_ran = 0; // the fresh sync gets the whole time again
        megaLog(QString("background: the phone paused this sync for %1 min, starting it again").arg(gap / 60));
        if (m_job && m_watcher.isRunning()) {
            m_job->cancel = 1; // its connections are most likely dead
            m_restart = true;
        }
        return;
    }
    m_ran += kTick;
    if (m_ran >= kStopSeconds && m_job)
        m_job->cancel = 1;
    if (m_ran >= kKillSeconds)
        onTooLong();
}

void HeadlessRunner::onDone()
{
    if (m_restart) {
        m_restart = false;
        delete m_job;
        m_job = 0;
        QTimer::singleShot(3000, this, SLOT(start())); // the phone may still be connecting
        return;
    }
    QString line = m_job ? m_job->summary() : QString();
    if (m_pauses > 0)
        line += QObject::tr(" (started again after the phone paused it)");
    finish(line);
}

void HeadlessRunner::finish(const QString &line)
{
    QSettings settings;
    settings.setValue("background/last", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm") + ": " + line);
    settings.sync();
    QTimer::singleShot(300, QCoreApplication::instance(), SLOT(quit()));
}

void HeadlessRunner::onTooLong()
{
    QSettings settings;
    settings.setValue("background/last", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm") + ": "
                      + QObject::tr("stopped after %1 s (the rest continues next time)").arg(kKillSeconds));
    settings.sync();
    _exit(1);
}
