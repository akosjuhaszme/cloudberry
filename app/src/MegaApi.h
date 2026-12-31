// SPDX-License-Identifier: MIT
// Blocking MEGA API calls (run them on a worker thread). JSON over
// https://g.api.mega.co.nz/cs through the bundled Mbed TLS client.
#ifndef MEGAAPI_H
#define MEGAAPI_H

#include "TlsHttp.h"

#include <QAtomicInt>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QVariant>

struct MegaSession {
    QString sid;          // session id for ?sid=
    QByteArray masterKey; // 16 bytes
    QString userHandle;   // owner handle in node keys
};

struct MegaNode {
    QString handle;
    QString parent;
    int type;             // 0 file, 1 folder, 2 Cloud Drive, 3 Inbox, 4 Rubbish bin
    QString name;
    qint64 size;
    qint64 timestamp;
    QByteArray aesKey;    // 16 bytes (empty if the key could not be decrypted)
    QByteArray iv;        // 8 bytes, files only
    QByteArray linkKey;   // files: the full 32-byte key that goes after '#' in a public link
    QByteArray attrJson;  // decrypted attributes, e.g. {"n":"name","c":"..."}; kept so a rename keeps the rest
    MegaNode() : type(0), size(0), timestamp(0) {}
};

// Turns a MEGA error code into a sentence.
QString megaErrorText(int code);

// Logs in with e-mail and password. Returns "" or an error text.
// Two-factor accounts: the first try ends with *apiError = -26 (code needed); keep *pwKey and *uh
// (derived from the password, which can then be forgotten) and call again with the 6-digit code.
QString megaLogin(const QString &email, const QString &password, MegaSession *session,
                  const QString &mfaCode = QString(), QByteArray *pwKey = 0, QByteArray *uh = 0, int *apiError = 0);
// Fetches the whole node tree of the account. Returns "" or an error text.
QString megaFetchNodes(const MegaSession &session, QList<MegaNode> *nodes);
// Downloads and decrypts one file into path (written to path + ".part" first).
// progress receives the bytes done; set cancel to non-zero to stop.
QString megaDownload(const MegaSession &session, const MegaNode &node, const QString &path,
                     QAtomicInt *progress, QAtomicInt *cancel);

// Decrypts one file and hands it to the sink as it arrives (no file on the phone).
QString megaStream(const MegaSession &session, const MegaNode &node, TlsSink sink, void *sinkCtx);

// Uploads a local file into the folder targetHandle as a new file (never
// overwrites). progress receives KiB done; set cancel to non-zero to stop.
QString megaUpload(const MegaSession &session, const QString &localPath, const QString &targetHandle,
                   QAtomicInt *progress, QAtomicInt *cancel, QString *newHandle,
                   const QString &replaces = QString());

// Creates a folder under parentHandle. Returns "" or an error text.
QString megaCreateFolder(const MegaSession &session, const QString &parentHandle, const QString &name,
                         QString *newHandle);

// Moves a node into another folder (also used to put items into the Rubbish bin).
QString megaMove(const MegaSession &session, const QString &handle, const QString &target);
// Public link of a file ("https://mega.nz/file/<id>#<key>"); anyone with the link can download it.
QString megaExportLink(const MegaSession &session, const MegaNode &node, QString *link);
// Gives a file or folder a new name; its other attributes are kept.
QString megaRename(const MegaSession &session, const MegaNode &node, const QString &name);
// Sets one attribute of a node (value "" removes it); the others are kept.
// "rr" is where MEGA's own apps restore an item from the Rubbish bin to.
QString megaSetAttr(const MegaSession &session, const MegaNode &node, const QString &key, const QString &value);
// Turns a file's public link off again.
QString megaRemoveLink(const MegaSession &session, const QString &handle);

// While MEGA's proof of work runs: number of hashes tried so far, else -1.
int megaHashcashProgress();
// Level (easiness 0-255) and round number of the current/last check.
void megaHashcashInfo(int *level, int *round);

// Diagnostic log, newest line first. Never contains secrets or the e-mail.
void megaLog(const QString &line);
QString megaLogText();
int megaLogSerial();

#endif
