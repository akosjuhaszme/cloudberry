// SPDX-License-Identifier: MIT
#include "IcloudDrive.h"

#include <QFile>
#include <QObject>
#include <QUrl>

static const char *kRoot = "FOLDER::com.apple.CloudDocs::root";

QString IcloudDrive::ready()
{
    m_signInAgain = false;
    if (!m_session.state().value("drivews").toString().isEmpty())
        return QString();
    const AppleSession::Outcome o = m_session.open();
    if (o == AppleSession::Ok)
        return QString();
    m_signInAgain = o == AppleSession::SignInAgain;
    return m_signInAgain ? QObject::tr("Apple ended the session. Sign in again.") : m_session.error();
}

QString IcloudDrive::errorText(const AppleSession::Reply &r)
{
    if (!r.error.isEmpty())
        return r.error;
    if (r.status == 401 || r.status == 403 || r.status == 421 || r.status == 423) {
        if (m_session.webAccessOff())
            return QObject::tr("Advanced Data Protection is on for this Apple Account, so CloudBerry cannot read its iCloud Drive.");
        m_signInAgain = r.status == 401 || r.status == 421;
        return m_signInAgain ? QObject::tr("Apple ended the session. Sign in again.") : QObject::tr("Apple denied access (HTTP %1).").arg(r.status);
    }
    if (r.status == 404)
        return QObject::tr("This item is no longer in iCloud Drive. Refresh the list.");
    if (r.status == 429)
        return QObject::tr("Apple asks to wait before trying again.");
    if (r.status >= 500)
        return QObject::tr("iCloud is temporarily unavailable (HTTP %1).").arg(r.status);
    return QObject::tr("iCloud error (HTTP %1).").arg(r.status);
}

QString IcloudDrive::list(const CloudEntry &folder, QList<CloudEntry> *entries)
{
    const QString error = ready();
    if (!error.isEmpty())
        return error;
    QVariantMap ask;
    ask.insert("drivewsid", folder.id.isEmpty() ? QString(kRoot) : folder.id);
    ask.insert("partialData", false);
    if (!folder.more.value("shareID").toMap().isEmpty())
        ask.insert("shareID", folder.more.value("shareID"));
    const AppleSession::Reply r = m_session.service("POST", "drivews", "/retrieveItemDetailsInFolders", QVariantList() << QVariant(ask));
    if (!r.ok())
        return errorText(r);
    if (!r.json.contains("items")) {
        const QString status = r.json.value("status").toString();
        return QObject::tr("iCloud did not show this folder.") + (status.isEmpty() ? QString() : " (" + status + ")");
    }
    const QVariantList items = r.json.value("items").toList();
    for (int i = 0; i < items.size(); ++i) {
        const QVariantMap m = items.at(i).toMap();
        CloudEntry e;
        e.id = m.value("drivewsid").toString();
        if (e.id.isEmpty())
            continue;
        e.folder = m.value("type").toString() != "FILE"; // FOLDER, or APP_LIBRARY for an app's own folder
        e.name = m.value("name").toString();
        if (!m.value("extension").toString().isEmpty())
            e.name += "." + m.value("extension").toString();
        if (!e.folder) {
            if (m.contains("size"))
                e.size = m.value("size").toLongLong();
            e.time = QDateTime::fromString(m.value("dateModified").toString().left(19), Qt::ISODate);
            e.time.setTimeSpec(Qt::UTC);
        }
        static const char *const kept[] = { "docwsid", "zone", "shareID" };
        for (size_t k = 0; k < sizeof kept / sizeof kept[0]; ++k)
            if (m.contains(kept[k]))
                e.more.insert(kept[k], m.value(kept[k]));
        // A document in someone else's shared folder is addressed through its owner.
        if (e.id.startsWith("FILE_IN_SHARED_FOLDER"))
            e.more.insert("owner", m.value("owner").toMap().value("ownerRecordName"));
        entries->append(e);
    }
    return QString();
}

QString IcloudDrive::stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info)
{
    const QString error = ready();
    if (!error.isEmpty())
        return error;
    if (file.size == 0) { // Apple answers an empty file with an error
        info->sized = true;
        return QString();
    }
    QString ask = "/ws/" + QString::fromLatin1(QUrl::toPercentEncoding(file.more.value("zone").toString())) + "/download/by_id";
    if (!file.more.value("owner").toString().isEmpty())
        ask += "/" + QString::fromLatin1(QUrl::toPercentEncoding(file.more.value("owner").toString()));
    ask += "?document_id=" + QString::fromLatin1(QUrl::toPercentEncoding(file.more.value("docwsid").toString()));
    AppleSession::Reply r = m_session.service("GET", "docws", ask, QVariant());
    if (!r.ok())
        return errorText(r);
    QString url = r.json.value("data_token").toMap().value("url").toString();
    info->package = url.isEmpty();
    if (info->package)
        url = r.json.value("package_token").toMap().value("url").toString();
    if (url.isEmpty())
        return QObject::tr("iCloud named no address for this file.");
    r = m_session.content(url, sink, sinkCtx);
    info->sized = r.sized;
    if (!r.ok())
        return errorText(r);
    return r.truncated ? QObject::tr("The connection broke off. Try again.") : QString();
}

QString IcloudDrive::download(const CloudEntry &file, QString *path, QAtomicInt *progress, QAtomicInt *cancel)
{
    QFile out(*path + ".part");
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QObject::tr("Cannot write %1: %2").arg(out.fileName(), out.errorString());
    FileSink sink = { &out, progress, cancel, 0, false };
    StreamInfo info;
    const QString error = stream(file, fileSink, &sink, &info);
    if (error.isEmpty() && info.package) {
        out.flush();
        QFile check(out.fileName());
        if (check.open(QIODevice::ReadOnly)) {
            const QByteArray head = check.read(2);
            const QString ending = head == "PK" ? ".zip" : head == "\x1f\x8b" ? ".gz" : "";
            if (!path->endsWith(ending, Qt::CaseInsensitive) && !QFile::exists(*path + ending))
                *path += ending;
        }
    }
    return finishDownload(sink, error, info.package || info.sized ? -1 : file.size, *path);
}
