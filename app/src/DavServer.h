// SPDX-License-Identifier: MIT
#ifndef DAVSERVER_H
#define DAVSERVER_H

#include "TlsHttp.h"

#include <QAtomicInt>
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

struct DavItem {
    QString name;
    bool folder;
    qint64 size;
    QDateTime time; // UTC, invalid if unknown
    QString tag;    // changes when the content does
    DavItem() : folder(false), size(0) {}
};

// What the server shows. Called from several threads. The functions return an HTTP
// status: 200, 404 (no such item) or 503 (the service cannot be reached now).
class DavTree
{
public:
    virtual ~DavTree() {}
    // The path is a list of names; an empty one is the top folder.
    virtual int find(const QStringList &path, DavItem *item) = 0;
    virtual int list(const QStringList &path, QList<DavItem> *items) = 0;
    // Sends the content of a file; true if all of it came.
    virtual bool send(const QStringList &path, TlsSink sink, void *sinkCtx) = 0;
};

// A small read-only WebDAV server for this phone only (127.0.0.1), as the File Manager's
// WebDAV client needs it. What that client expects was found out by the Tendrive project,
// see third_party/tendrive. Everything that would change a file is refused.
class DavServer
{
public:
    DavServer(DavTree *tree, const QByteArray &secret);
    ~DavServer();
    // Port 0: any free one. Returns "" or an error text.
    QString open(int port);
    int port() const { return m_port; }
    // Serves until quit() or a QUIT request with the password.
    void run();
    void quit();

    void handle(int fd); // one connection
    void release() { m_open.fetchAndAddOrdered(-1); }

    // For the app: is the server there, and stop it. Blocks for a moment.
    static bool ask(int port, const QByteArray &secret, const char *method);
    // An update of the app does not end a service that is already running. Ends one of
    // another build; true if there was one, so a new one has to be started. Blocks.
    static bool endOld(int port, const QByteArray &secret);

private:
    void propfind(int fd, const QStringList &path, bool children);
    void get(int fd, const QStringList &path, bool head);

    DavTree *m_tree;
    QByteArray m_auth;
    int m_fd, m_port;
    QAtomicInt m_quit, m_open;
};

// One line in the service's own log file, which the app shows. No names of files.
void davLog(const QString &line);
QString davLogFile();
QString davLogText(); // its last lines, newest first

#endif
