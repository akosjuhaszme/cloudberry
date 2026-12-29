// SPDX-License-Identifier: MIT
#include "LocalFiles.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>

static const char *kDownloadDir = "/accounts/1000/shared/downloads";

QString sizeText(qint64 bytes)
{
    if (bytes < 1024)
        return QObject::tr("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QObject::tr("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    if (bytes < qint64(1024) * 1024 * 1024)
        return QObject::tr("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
    return QObject::tr("%1 GB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

QString freeDownloadPath(const QString &name)
{
    QString safe = name;
    safe.replace('/', '_');
    QDir().mkpath(QString::fromLatin1(kDownloadDir));
    const QString dir = QString::fromLatin1(kDownloadDir) + "/";
    if (!QFileInfo(dir + safe).exists())
        return dir + safe;
    const QFileInfo fi(safe);
    const QString base = fi.completeBaseName();
    const QString ext = fi.suffix().isEmpty() ? QString() : "." + fi.suffix();
    for (int i = 1; i < 1000; ++i) {
        const QString p = dir + QString("%1 (%2)%3").arg(base).arg(i).arg(ext);
        if (!QFileInfo(p).exists())
            return p;
    }
    return dir + safe;
}
