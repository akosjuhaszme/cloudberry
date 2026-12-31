// SPDX-License-Identifier: MIT
#include "FileSource.h"
#include "DavServer.h"
#include "DriveSync.h"

#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegExp>
#include <QSettings>
#include <QVariantMap>
#include <bb/data/JsonDataAccess>

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const char *const kMark = "@@CLOUDBERRY@@";
static const char *const kLine = "servers:json:";
static const char *const kRecords = "/pps/system/filesystem/remote/";
static const char *const kShared = "/accounts/1000/shared/";
static const char *const kClient = "sys.cfs.webdav.todtm";
static const char *const kOldName = "CloudBerry-Online"; // one entry for all clouds, until 0.11.0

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

QString filesServersLine(const QString &status, const QByteArray &secret, const QStringList &names)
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
        if (m.value("port").toInt() != kFilesPort || !m.value("server_addr").toString().startsWith("http://127.0.0.1"))
            kept << items.at(i); // someone else's, BlackBerry Link's for example
    }
    for (int i = 0; i < names.size(); ++i)
        kept << QString("{\"server_name\":\"%1\",\"server_addr\":\"http://127.0.0.1/%1\",\"username\":\"u\",\"password\":\"%2\",\"port\":%3}")
                .arg(names.at(i), QString::fromLatin1(secret)).arg(kFilesPort);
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

static QString writeServers(const QByteArray &secret, const QStringList &names, QString *script)
{
    QString status;
    const QString error = readStatus(&status);
    if (!error.isEmpty())
        return error;
    const QString line = filesServersLine(status, secret, names);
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

QStringList filesAccounts()
{
    QSettings settings;
    settings.sync();
    QStringList names; // as in files.cpp
    if (settings.value("dropbox/on").toBool())
        names << "Dropbox";
    if (settings.value("icloud/on").toBool())
        names << "iCloud";
    if (!settings.value("session/sid").toString().isEmpty())
        names << "MEGA";
    return names;
}

static QStringList allNames()
{
    return QStringList() << "Dropbox" << "iCloud" << "MEGA" << kOldName;
}

// Is the link in the shared folder one that filesRegister() made? Does not follow it:
// that would start the client.
static bool ourLink(const QString &name)
{
    const QFileInfo link(kShared + name);
    return link.isSymLink() && link.symLinkTarget().contains(QLatin1String(kClient)) && link.symLinkTarget().endsWith("/" + name);
}

// What 0.10 and 0.11 left. The name is only ours, so it does not matter how it looks.
static bool oldEntry()
{
    return QFileInfo(QString(kShared) + kOldName).isSymLink() || QFileInfo(QString(kRecords) + kOldName).exists();
}

// Something of another app has this name, BlackBerry's own Dropbox entry for example.
static bool taken(const QString &name)
{
    if (name == QLatin1String(kOldName))
        return false;
    const QFileInfo link(kShared + name);
    if (link.isSymLink() ? !ourLink(name) : link.exists())
        return true;
    QFile record(kRecords + name);
    return record.open(QIODevice::ReadOnly) && !record.readAll().contains(kClient);
}

static QString apply(const QByteArray &secret, const QStringList &accounts, bool restartClient)
{
    // A client that still has the old list would bring the old entry back.
    restartClient = restartClient || oldEntry();
    QStringList names, gone;
    const QStringList all = allNames();
    for (int i = 0; i < all.size(); ++i) {
        if (taken(all.at(i))) {
            if (accounts.contains(all.at(i)))
                davLog("another app has an entry named " + all.at(i));
        } else {
            (accounts.contains(all.at(i)) ? names : gone) << all.at(i);
        }
    }
    if (names.isEmpty() && !accounts.isEmpty())
        return QObject::tr("The shared folder already has something named %1.").arg(accounts.first());

    QString script, out;
    QString error = writeServers(secret, names, &script);
    if (!error.isEmpty())
        return error;
    script += QString(
        "APP=$(echo /accounts/1000/appserv/%1.*)\n"
        "D=$(echo /accounts/1000/appdata/%1.*)\n"
        "gone() { S=%2$1; if [ -L \"$S\" ]; then rm -f \"$S\"; fi; rm -f %3$1; }\n"
        "add() {\n"
        "gone $1\n"
        "ln -s \"$APP/fs/mounts/$1\" \"$S\" && cat > %3$1 <<CB_EOF && chmod 666 %3$1 && echo done-$1-\n"
        "name::$1\n"
        "app_name::${APP##*/}\n"
        "_SERVICEPATH::$APP/fs/mounts\n"
        "mount::$APP/fs/mounts/$1\n"
        "public::$S\n"
        "online::true\n"
        "perimeter::personal\n"
        "pausable::false\n"
        "pinnable::false\n"
        "supports_extended_provider_data::false\n"
        "CB_EOF\n"
        "}\n").arg(QLatin1String(kClient), QLatin1String(kShared), QLatin1String(kRecords));
    for (int i = 0; i < gone.size(); ++i)
        script += "gone " + gone.at(i) + "\n";
    if (!names.isEmpty()) {
        script += "if [ ! -d \"$APP\" ]; then echo no-client; else\n";
        for (int i = 0; i < names.size(); ++i)
            script += "add " + names.at(i) + "\n";
        script += "fi\n";
    }
    if (restartClient) {
        script += QLatin1String(kStopClient);
        // The client's copies of opened files of clouds that are no longer shown; only while it does not run.
        script += "if [ -z \"$(T)\" ]; then\n";
        for (int i = 0; i < gone.size(); ++i)
            script += "rm -rf \"$D/data/cfs/" + gone.at(i) + "/cache\"\n";
        script += "fi\n";
    }
    script += "echo all-done\n";
    error = runRoot(script, &out);
    if (!error.isEmpty())
        return error;
    if (out.contains("no-client"))
        return QObject::tr("This phone has no WebDAV client for the File Manager.");
    bool good = out.contains("all-done") && !out.contains("fail-servers");
    for (int i = 0; i < names.size(); ++i)
        good = good && out.contains("done-" + names.at(i) + "-");
    if (!good)
        return QObject::tr("The File Manager could not be told about the clouds: %1").arg(out.trimmed().left(200));
    if (out.contains("client-still-runs"))
        davLog("the File Manager's WebDAV client did not stop; the change shows after it ends by itself");
    davLog("File Manager entries: " + (names.isEmpty() ? QString("none") : names.join(", ")));
    return QString();
}

QString filesRegister(const QByteArray &secret, bool restartClient)
{
    if (!QRegExp("[0-9a-f]{32}").exactMatch(QString::fromLatin1(secret))) // it goes into a root script
        return QObject::tr("The drive has no usable password.");
    return apply(secret, filesAccounts(), restartClient);
}

QString filesUnregister()
{
    return apply(QByteArray(), QStringList(), true);
}

bool filesRegistered()
{
    if (oldEntry())
        return false;
    const QStringList accounts = filesAccounts(), all = allNames();
    for (int i = 0; i < all.size(); ++i) {
        const QString &name = all.at(i);
        if (accounts.contains(name) ? !taken(name) && !(ourLink(name) && QFileInfo(kRecords + name).exists()) : ourLink(name))
            return false;
    }
    return true;
}

void filesWatchIcon(const QString &name)
{
    const QByteArray record = (kRecords + name).toLatin1();
    int count = 0;
    time_t since = 0;
    for (;;) {
        const int fd = ::open((record + "?wait").constData(), O_RDONLY | O_CLOEXEC);
        while (fd >= 0) {
            char buf[4096];
            const ssize_t n = ::read(fd, buf, sizeof buf); // sleeps until something changes
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                break;
            const QByteArray text(buf, int(n));
            if (!text.contains("\nicon_path:") || !text.contains(kClient))
                continue;
            const int out = ::open(record.constData(), O_WRONLY | O_APPEND | O_CLOEXEC);
            const bool written = out >= 0 && ::write(out, "-icon_path\n", 11) == 11; // PPS: removes the attribute
            const QString problem = written ? QString() : QString::fromLocal8Bit(strerror(errno));
            if (out >= 0)
                ::close(out);
            if (count == 0)
                davLog("icon of " + name + (written ? ": cloud" : ": " + problem));
            if (time(0) - since > 60) {
                since = time(0);
                count = 0;
            }
            if (++count >= 5 || !written) // the client insists; do not fight without end
                sleep(600);
        }
        if (fd >= 0)
            ::close(fd);
        sleep(600); // no such entry now
    }
}
