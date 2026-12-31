// SPDX-License-Identifier: MIT
#ifndef FILESOURCE_H
#define FILESOURCE_H

#include <QByteArray>
#include <QString>
#include <QStringList>

// Tells the phone's File Manager about the clouds that DavServer serves, each signed-in one
// with an entry of its own (Dropbox, iCloud, MEGA; the File Manager sorts them): sources of the
// phone's own WebDAV client (sys.cfs.webdav.todtm). Needs root. The system forgets it when
// the phone restarts. The method is Tendrive's (MIT), see third_party/tendrive.
static const int kFilesPort = 47821;
static const char *const kFilesTarget = "com.github.akosjuhaszme.cloudberry.files"; // see bar-descriptor.xml

// The signed-in clouds by the names of their entries, which are also the top folders of
// DavServer's tree. Without spaces: they are part of an address.
QStringList filesAccounts();

// All return "" or an error text and block; for a worker thread.
// Makes the entries match filesAccounts(): adds, and removes those of clouds signed out.
// restartClient: the File Manager's WebDAV client reads its list only when it starts, so
// a running one is ended (the system starts it again when it is needed).
QString filesRegister(const QByteArray &secret, bool restartClient);
QString filesUnregister();
// True if there is nothing for filesRegister() to do.
bool filesRegistered();

// The WebDAV client gives its entries the picture of a computer each time it starts; without
// it the File Manager draws a cloud. Takes it away, never returns. For a thread of the service.
void filesWatchIcon(const QString &name);

// ---- For the tests ----
// The elements of a JSON array as they stand there; false if it is not one.
bool jsonArrayItems(const QString &json, QStringList *items);
// The new "servers" line without our old entries and with these new ones.
// Empty if the old line cannot be understood; then nothing may be changed.
QString filesServersLine(const QString &status, const QByteArray &secret, const QStringList &names);

#endif
