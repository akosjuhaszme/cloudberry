// SPDX-License-Identifier: MIT
#ifndef HEADLESSRUNNER_H
#define HEADLESSRUNNER_H

#include "DriveSync.h"

#include <QDateTime>
#include <QFutureWatcher>
#include <QObject>

// Runs one background sync (always available items + camera upload) without a
// window, writes a one-line result for the app, then quits.
class HeadlessRunner : public QObject
{
    Q_OBJECT
public:
    explicit HeadlessRunner(QObject *parent = 0);

private slots:
    void start();
    void onDone();
    void onTick();
    void onTooLong();

private:
    void finish(const QString &line);
    DriveJob *m_job;
    QFutureWatcher<void> m_watcher;
    QDateTime m_lastTick;
    int m_ran;       // seconds of running time, pauses not counted
    int m_pauses;
    bool m_restart;  // start a fresh sync when the current one has stopped
};

#endif
