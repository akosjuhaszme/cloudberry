// SPDX-License-Identifier: MIT
#ifndef DRIVESYNC_H
#define DRIVESYNC_H

#include "MegaApi.h"

#include <QAtomicInt>
#include <QMutex>
#include <QMutexLocker>
#include <QList>
#include <QSet>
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
//   uploaded; an edited file is uploaded as a new MEGA version (the old one
//   stays as a version). Changed on both sides: both copies are kept.
// - A file deleted on one side is not deleted on the other, and not copied back.

static const char *const kDriveRoot = "/accounts/1000/shared/misc/MEGA";
// The entry "MEGA offline" of the File Manager: the copies, which open without a network.
static const char *const kDrivePublic = "/accounts/1000/shared/MEGA-offline";
static const char *const kDrivePps = "/pps/system/filesystem/remote/MEGA-offline";
// Until 0.11.0. The entry "MEGA" is now all of MEGA, online (FileSource).
static const char *const kDriveOldPublic = "/accounts/1000/shared/MEGA";
static const char *const kDriveOldPps = "/pps/system/filesystem/remote/CloudBerry";

struct DriveJob {
    MegaSession session;
    QStringList offline;     // handles marked "always available"
    QString statePath;       // sync state file in the app's data folder
    bool camera;             // upload new camera pictures to "Camera Uploads"
    qint64 cameraSince;      // only pictures taken after this (seconds since 1970)
    QString cameraStatePath; // names already uploaded
    qint64 maxBytes;         // 0 = no limit; the background program skips larger files
    QAtomicInt progress;     // KiB of the current transfer
    QAtomicInt cancel;
    // results
    QString error;
    int downloaded, uploaded, skipped, failed, cameraUploaded, tooBig, conflicts;
    QString lastFailure;
    QMutex mutex;            // guards current
    QString current;         // file being transferred (written by the worker)
    void setCurrent(const QString &c) { QMutexLocker l(&mutex); current = c; }
    QString currentName() { QMutexLocker l(&mutex); return current; }
    DriveJob() : camera(false), cameraSince(0), maxBytes(0), downloaded(0), uploaded(0), skipped(0), failed(0),
                 cameraUploaded(0), tooBig(0), conflicts(0) {}
    QString summary() const;
};

// Runs the "Always available" sync and the camera upload. Takes a lock so the
// app and its background program never run at the same time; returns at once
// (error set) if the other one is busy.
void driveRun(DriveJob *job);

// Builds a job from the saved settings (session, marked items, camera upload).
// Returns 0 when signed out or when there is nothing to do.
class QSettings;
DriveJob *driveJobFromSettings(QSettings &settings);

static const char *const kCameraDir = "/accounts/1000/shared/camera";
static const char *const kCameraFolder = "Camera Uploads";

// Phone paths (relative to kDriveRoot) of files that were on MEGA at the last sync.
// A phone file in this list but not on MEGA was deleted or moved there; sync leaves it alone.
QSet<QString> driveKnownFiles();
// Forget such a file so the next sync uploads it again. False if a sync is running.
bool driveForget(const QString &rel);

// Shows / hides the drive in the File Manager (needs root: /bin/__root).
// Returns "" or an error text.
QString driveRegister();
QString driveUnregister();
bool driveRegistered();
// The File Manager forgets the drive when the phone restarts. If the user had switched it
// on, this shows it again; otherwise it does nothing. True if it was missing and is back.
bool driveRestore();
// The user has switched the entry on, whether or not the File Manager still knows it.
bool driveWanted();

#endif
