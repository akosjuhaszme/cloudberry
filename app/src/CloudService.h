// SPDX-License-Identifier: MIT
#ifndef CLOUDSERVICE_H
#define CLOUDSERVICE_H

#include "TlsHttp.h"

#include <QAtomicInt>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QVariantMap>

class QFile;

// Sends one request; replaced by a fake server in the host tests.
struct CloudHttp {
    virtual ~CloudHttp() {}
    // With a sink, the body of a 200 answer goes there instead of into the result.
    virtual TlsHttpResult request(const char *method, const std::string &host, const std::string &path,
                                  const std::vector<std::string> &headers, const std::string &body,
                                  TlsSink sink, void *sinkCtx) = 0;
};

// A file or folder of Dropbox or iCloud Drive.
struct CloudEntry {
    QString id;       // empty for the top folder
    QString name;
    bool folder;
    qint64 size;      // -1 if unknown
    QDateTime time;   // UTC, invalid if unknown
    bool canDownload; // false for documents that exist only online
    QVariantMap more; // what the service needs besides the id
    CloudEntry() : folder(false), size(-1), canDownload(true) {}
};

// What a service says about the file that it sends.
struct StreamInfo {
    bool sized;   // the answer named its length and all of it came
    bool package; // a document that is a folder inside, sent as an archive; set before the first byte
    StreamInfo() : sized(false), package(false) {}
};

// Browsing and downloading, nothing is changed on the server. Blocking, for a worker
// thread. The functions return "" or an error text.
class CloudService
{
public:
    CloudService() : m_signInAgain(false) {}
    virtual ~CloudService() {}
    virtual QString list(const CloudEntry &folder, QList<CloudEntry> *entries) = 0;
    // Sends the content of a file to the sink. May run without the sink being called (empty file).
    virtual QString stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info) = 0;
    // Writes to path + ".part" first. *path may get another ending. progress receives KiB.
    virtual QString download(const CloudEntry &file, QString *path, QAtomicInt *progress, QAtomicInt *cancel) = 0;
    virtual QVariantMap state() const = 0; // to be stored; private
    bool signInAgain() const { return m_signInAgain; }

protected:
    bool m_signInAgain; // the last error means that the session has ended
};

// Writes the file of a download while it arrives.
struct FileSink {
    QFile *file;
    QAtomicInt *progress, *cancel;
    qint64 done;
    bool writeError;
};
bool fileSink(const char *data, size_t len, void *ctx);
// Checks a finished download and gives it its name. size -1: not known.
QString finishDownload(const FileSink &sink, const QString &error, qint64 size, const QString &path);

#endif
