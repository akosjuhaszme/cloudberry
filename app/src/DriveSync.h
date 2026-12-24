// SPDX-License-Identifier: MIT
#ifndef DRIVESYNC_H
#define DRIVESYNC_H

#include "MegaApi.h"

#include <QAtomicInt>
#include <QMutex>
#include <QMutexLocker>
#include <QList>
#include <QString>
#include <QStringList>

// "Always available" items: copies of chosen MEGA folders and files kept in a
// folder on the phone that the BB10 File Manager shows as a drive.
//
// Rules of this first version (nothing is ever deleted on either side):
// - MEGA -> phone: marked files (and everything under marked folders) are
//   downloaded; a file that changed on MEGA is downloaded again if the phone
//   copy was not edited since the last sync.
// - phone -> MEGA: new files (and new subfolders) inside a marked folder are
//   uploaded. Edits of existing files on the phone are not uploaded yet.
// - A file deleted on one side is not deleted on the other, and not copied back.

static const char *const kDriveRoot = "/accounts/1000/shared/misc/MEGA";
static const char *const kDrivePublic = "/accounts/1000/shared/MEGA";
static const char *const kDrivePps = "/pps/system/filesystem/remote/CloudBerry";

struct DriveJob {
    MegaSession session;
    QStringList offline;     // handles marked "always available"
    QString statePath;       // sync state file in the app's data folder
    QAtomicInt progress;     // KiB of the current transfer
    QAtomicInt cancel;
    // results
    QString error;
    int downloaded, uploaded, skipped, failed;
    QString lastFailure;
    QMutex mutex;            // guards current
    QString current;         // file being transferred (written by the worker)
    void setCurrent(const QString &c) { QMutexLocker l(&mutex); current = c; }
    QString currentName() { QMutexLocker l(&mutex); return current; }
    DriveJob() : downloaded(0), uploaded(0), skipped(0), failed(0) {}
};

void driveRun(DriveJob *job);

// Shows / hides the drive in the File Manager (needs root: /bin/__root).
// Returns "" or an error text.
QString driveRegister();
QString driveUnregister();
bool driveRegistered();

#endif
