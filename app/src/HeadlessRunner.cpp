// SPDX-License-Identifier: MIT
#include "HeadlessRunner.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSettings>
#include <QTimer>
#include <QtCore/QtConcurrentRun>
#include <unistd.h>

static const int kStopSeconds = 70;   // ask the transfer to stop
static const int kKillSeconds = 85;   // a connection that hangs cannot be interrupted

HeadlessRunner::HeadlessRunner(QObject *parent)
    : QObject(parent), m_job(0)
{
    connect(&m_watcher, SIGNAL(finished()), this, SLOT(onDone()));
    QTimer::singleShot(0, this, SLOT(start()));
    QTimer::singleShot(kStopSeconds * 1000, this, SLOT(onStop()));
    QTimer::singleShot(kKillSeconds * 1000, this, SLOT(onTooLong()));
}

static void runJob(DriveJob *job)
{
    driveRun(job);
}

void HeadlessRunner::start()
{
    QSettings settings;
    m_job = driveJobFromSettings(settings);
    if (!m_job) {
        finish(QObject::tr("nothing to do (signed out, or nothing marked)"));
        return;
    }
    m_job->maxBytes = 25 * 1024 * 1024; // larger files wait for the open app
    m_watcher.setFuture(QtConcurrent::run(&runJob, m_job));
}

void HeadlessRunner::onStop()
{
    if (m_job)
        m_job->cancel = 1;
}

void HeadlessRunner::onDone()
{
    finish(m_job ? m_job->summary() : QString());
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
