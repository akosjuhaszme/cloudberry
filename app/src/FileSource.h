// SPDX-License-Identifier: MIT
#ifndef FILESOURCE_H
#define FILESOURCE_H

#include <QByteArray>
#include <QString>
#include <QStringList>

// Tells the phone's File Manager about the drive that DavServer serves: a source of the
// phone's own WebDAV client (sys.cfs.webdav.todtm). Needs root. The system forgets it when
// the phone restarts. The method is Tendrive's (MIT), see third_party/tendrive.
static const char *const kFilesName = "CloudBerry-Online"; // shown by the File Manager
static const int kFilesPort = 47821;

// All return "" or an error text and block; for a worker thread.
// restartClient: the File Manager's WebDAV client reads its list only when it starts, so
// a running one is ended (the system starts it again when it is needed).
QString filesRegister(const QByteArray &secret, bool restartClient);
QString filesUnregister();
bool filesRegistered();

// ---- For the tests ----
// The elements of a JSON array as they stand there; false if it is not one.
bool jsonArrayItems(const QString &json, QStringList *items);
// The new "servers" line without our old entry and, with a secret, with a new one.
// Empty if the old line cannot be understood; then nothing may be changed.
QString filesServersLine(const QString &status, const QByteArray &secret);

#endif
