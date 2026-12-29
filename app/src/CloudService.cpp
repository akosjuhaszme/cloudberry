// SPDX-License-Identifier: MIT
#include "CloudService.h"

#include <QFile>
#include <QObject>

bool fileSink(const char *data, size_t len, void *ctx)
{
    FileSink *s = static_cast<FileSink *>(ctx);
    if (int(*s->cancel) != 0)
        return false;
    if (s->file->write(data, qint64(len)) != qint64(len)) {
        s->writeError = true;
        return false;
    }
    s->done += qint64(len);
    *s->progress = int(s->done / 1024);
    return true;
}

QString finishDownload(const FileSink &sink, const QString &error, qint64 size, const QString &path)
{
    const bool flushed = sink.file->flush();
    sink.file->close();
    const QString part = sink.file->fileName();
    QString e;
    if (int(*sink.cancel) != 0)
        e = QObject::tr("Download cancelled.");
    else if (sink.writeError || !flushed)
        e = QObject::tr("Writing the file failed (storage full?).");
    else if (!error.isEmpty())
        e = error;
    else if (size >= 0 && sink.done != size)
        e = QObject::tr("Download incomplete (%1 of %2 bytes).").arg(sink.done).arg(size);
    else if (!QFile::rename(part, path))
        e = QObject::tr("Could not rename the downloaded file.");
    if (!e.isEmpty())
        QFile::remove(part);
    return e;
}
