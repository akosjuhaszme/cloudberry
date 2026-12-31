// SPDX-License-Identifier: MIT
#include "FileSource.h"
#include "DavServer.h"

#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegExp>
#include <QVariantMap>
#include <bb/data/JsonDataAccess>

#include <fcntl.h>
#include <unistd.h>

static const char *const kMark = "@@CLOUDBERRY@@";
static const char *const kLine = "servers:json:";

bool jsonArrayItems(const QString &json, QStringList *items)
{
    const QString s = json.trimmed();
    if (s.size() < 2 || s.at(0) != '[' || s.at(s.size() - 1) != ']')
        return false;
    int depth = 0;
    bool text = false;
    QString item;
    for (int i = 1; i < s.size() - 1; ++i) {
        const QChar c = s.at(i);
        item += c;
        if (text) {
            if (c == '\\' && i + 1 < s.size() - 1)
                item += s.at(++i);
            else if (c == '"')
                text = false;
        } else if (c == '"') {
            text = true;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            if (--depth < 0)
                return false;
        } else if (c == ',' && depth == 0) {
            item.chop(1);
            items->append(item.trimmed());
            item.clear();
        }
    }
    if (text || depth != 0)
        return false;
    if (!item.trimmed().isEmpty())
        items->append(item.trimmed());
    else if (!items->isEmpty())
        return false;
    return true;
}

QString filesServersLine(const QString &status, const QByteArray &secret)
{
    QString old;
    const QStringList lines = status.split('\n');
    for (int i = 0; i < lines.size(); ++i)
        if (lines.at(i).startsWith(QLatin1String(kLine)))
            old = lines.at(i).mid(int(qstrlen(kLine))).trimmed();
    QStringList items, kept;
    if (!old.isEmpty() && !jsonArrayItems(old, &items))
        return QString();
    for (int i = 0; i < items.size(); ++i) {
        bb::data::JsonDataAccess json;
        const QVariantMap m = json.loadFromBuffer(items.at(i).toUtf8()).toMap();
        if (json.hasError() || m.isEmpty())
            return QString();
        if (m.value("server_name").toString() != QLatin1String(kFilesName))
            kept << items.at(i); // someone else's, BlackBerry Link's for example
    }
    if (!secret.isEmpty())
        kept << QString("{\"server_name\":\"%1\",\"server_addr\":\"http://127.0.0.1\",\"username\":\"u\",\"password\":\"%2\",\"port\":%3}")
                .arg(QLatin1String(kFilesName), QString::fromLatin1(secret)).arg(kFilesPort);
    return QLatin1String(kLine) + "[" + kept.join(",") + "]";
}

// Runs a script as root. The helper always ends with 0, so the script has to say what it did.
static QString runRoot(const QString &script, QString *output)
{
    // The root shell must not inherit the app's connections to the system.
    for (long fd = 3, max = qMin(sysconf(_SC_OPEN_MAX), 4096L); fd < max; ++fd)
        fcntl(int(fd), F_SETFD, FD_CLOEXEC);
    QProcessEnvironment env;
    env.insert("PATH", "/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin:/base/bin");
    env.insert("HOME", "/root");
    QProcess proc;
    proc.setProcessEnvironment(env);
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(QFileInfo("/bin/__root").exists() ? "/bin/__root" : "/base/bin/__root");
    if (!proc.waitForStarted(5000))
        return QObject::tr("Root is not available (%1).").arg(proc.errorString());
    proc.write(("cd /\n" + script + "exit\n").toUtf8());
    proc.closeWriteChannel();
    if (!proc.waitForFinished(30000)) {
        proc.kill();
        proc.waitForFinished(2000);
        return QObject::tr("The root command did not finish.");
    }
    *output = QString::fromUtf8(proc.readAll());
    return QString();
}

static QString readStatus(QString *status)
{
    QString out;
    const QString error = runRoot(QString("cat /pps/system/cfs/webdav/status 2>&1\necho %1\n").arg(QLatin1String(kMark)), &out);
    if (!error.isEmpty())
        return error;
    const int mark = out.indexOf(QLatin1String(kMark));
    if (mark < 0)
        return QObject::tr("Root gave no answer. Is root switched on?");
    *status = out.left(mark);
    return QString();
}

static QString writeServers(const QByteArray &secret, QString *script)
{
    QString status;
    const QString error = readStatus(&status);
    if (!error.isEmpty())
        return error;
    const QString line = filesServersLine(status, secret);
    if (line.isEmpty())
        return QObject::tr("The File Manager's list of servers could not be read, so nothing was changed.");
    // A here-document: the shell must not touch what other programs wrote there.
    *script = "cat >> /pps/system/cfs/webdav/status <<'CB_EOF' || echo fail-servers\n" + line + "\nCB_EOF\n";
    return QString();
}

static const char *const kStopClient =
    "T() { pidin -f an | grep sys.cfs.webdav.todtm | grep -v grep | sed -n 's/^ *\\([0-9][0-9]*\\) .*/\\1/p'; }\n"
    "for p in $(T); do kill -TERM $p; done\n"
    "for i in 1 2 3 4 5 6 7 8; do if [ -z \"$(T)\" ]; then break; fi; sleep 1; done\n"
    "if [ -n \"$(T)\" ]; then echo client-still-runs; fi\n";

QString filesRegister(const QByteArray &secret, bool restartClient)
{
    if (!QRegExp("[0-9a-f]{32}").exactMatch(QString::fromLatin1(secret))) // it goes into a root script
        return QObject::tr("The drive has no usable password.");
    QString script, out;
    QString error = writeServers(secret, &script);
    if (!error.isEmpty())
        return error;
    script += QString(
        "N=%1\n"
        "S=/accounts/1000/shared/$N\n"
        "R=/pps/system/filesystem/remote/$N\n"
        "APP=$(echo /accounts/1000/appserv/sys.cfs.webdav.todtm.*)\n"
        "if [ ! -d \"$APP\" ]; then echo no-client\n"
        "elif [ -e \"$S\" ] && [ ! -L \"$S\" ]; then echo name-taken\n"
        "else\n"
        "rm -f \"$S\"\n"
        "ln -s \"$APP/fs/mounts/$N\" \"$S\" && cat > \"$R\" <<CB_EOF && echo source-done\n"
        "name::$N\n"
        "app_name::${APP##*/}\n"
        "_SERVICEPATH::$APP/fs/mounts\n"
        "mount::$APP/fs/mounts/$N\n"
        "public::$S\n"
        "online::true\n"
        "perimeter::personal\n"
        "pausable::false\n"
        "pinnable::false\n"
        "supports_extended_provider_data::false\n"
        "CB_EOF\n"
        "fi\n").arg(QLatin1String(kFilesName));
    if (restartClient)
        script += QLatin1String(kStopClient);
    error = runRoot(script, &out);
    if (!error.isEmpty())
        return error;
    if (out.contains("no-client"))
        return QObject::tr("This phone has no WebDAV client for the File Manager.");
    if (out.contains("name-taken"))
        return QObject::tr("The shared folder already has something named %1.").arg(QLatin1String(kFilesName));
    if (out.contains("fail-servers") || !out.contains("source-done"))
        return QObject::tr("The File Manager could not be told about the drive: %1").arg(out.trimmed().left(200));
    if (out.contains("client-still-runs"))
        davLog("the File Manager's WebDAV client did not stop; the drive works after it ends by itself");
    return QString();
}

QString filesUnregister()
{
    QString script, out;
    QString error = writeServers(QByteArray(), &script);
    if (!error.isEmpty())
        return error;
    script += QString(
        "S=/accounts/1000/shared/%1\n"
        "if [ -L \"$S\" ]; then rm -f \"$S\"; fi\n"
        "rm -f /pps/system/filesystem/remote/%1\n"
        "D=$(echo /accounts/1000/appdata/sys.cfs.webdav.todtm.*)\n").arg(QLatin1String(kFilesName));
    script += QLatin1String(kStopClient);
    // The client's copies of opened files; only while it does not run.
    script += QString("if [ -z \"$(T)\" ] && [ -d \"$D/data/cfs/%1/cache\" ]; then rm -rf \"$D/data/cfs/%1/cache\"; fi\necho all-done\n")
        .arg(QLatin1String(kFilesName));
    error = runRoot(script, &out);
    if (error.isEmpty() && (!out.contains("all-done") || out.contains("fail-servers")))
        error = QObject::tr("The drive could not be removed: %1").arg(out.trimmed().left(200));
    return error;
}

bool filesRegistered()
{
    return QFileInfo("/pps/system/filesystem/remote/" + QString::fromLatin1(kFilesName)).exists();
}
