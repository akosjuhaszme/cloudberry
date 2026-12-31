// SPDX-License-Identifier: MIT
// The File Manager service: a second background program that stays. It serves the signed-in
// clouds to the phone's File Manager (DavServer) and sleeps while nobody asks. Started by
// the app and by a timer (after a restart of the phone); a second start changes nothing.
#include "CloudStore.h"
#include "CloudTree.h"
#include "DriveSync.h"
#include "DropboxApi.h"
#include "FileSource.h"
#include "IcloudDrive.h"
#include "MegaDrive.h"
#include "MemoryLimit.h"

#include <QDateTime>
#include <QFileInfo>
#include <QSettings>
#include <QTextCodec>
#include <bb/Application>
#include <bb/system/InvokeManager>

#include <pthread.h>
#include <signal.h>
#include <unistd.h>

class StoredAccounts : public CloudAccounts
{
public:
    virtual QString name(int account) const
    {
        static const char *const names[Count] = { "MEGA", "Dropbox", "iCloud" }; // the entries, see filesAccounts()
        return QString::fromLatin1(names[account]);
    }
    virtual QString stamp(int account)
    {
        QSettings settings;
        if (account == 0)
            return settings.value("session/sid").toString();
        const QString id = service(account);
        const QFileInfo file(cloudStateFile(id));
        if (!settings.value(id + "/on").toBool() || !file.exists())
            return QString();
        return QString::number(file.lastModified().toTime_t()) + "/" + QString::number(file.size());
    }
    virtual CloudService *open(int account, const QVariantMap *state)
    {
        if (account == 0) {
            QSettings settings;
            MegaSession session;
            session.sid = settings.value("session/sid").toString();
            session.masterKey = QByteArray::fromBase64(settings.value("session/key").toByteArray());
            session.userHandle = settings.value("session/user").toString();
            return session.sid.isEmpty() || session.masterKey.size() != 16 ? 0 : new MegaDrive(session, &sending);
        }
        const QVariantMap stored = state ? *state : cloudLoadState(service(account));
        if (stored.isEmpty())
            return 0;
        if (account == 1)
            return new DropboxApi(&m_http, stored);
        return new IcloudDrive(&m_http, stored);
    }

private:
    static QString service(int account) { return QString::fromLatin1(account == 1 ? "dropbox" : "icloud"); }
    RealHttp m_http;
};

static void *watchIcon(void *name)
{
    filesWatchIcon(QString::fromLatin1(static_cast<const char *>(name)));
    return 0;
}

static void *serveForEver(void *arg)
{
    static_cast<DavServer *>(arg)->run();
    davLog("service stopped");
    _exit(0);
    return 0;
}

// The system forgets the drive when the phone restarts. Root may need a moment then.
static void *registerAgain(void *)
{
    for (int attempt = 0; attempt < 3 && !filesRegistered(); ++attempt) {
        if (attempt)
            sleep(30);
        driveRestore(); // before the entry "MEGA" takes the old place of the copies
        const QByteArray secret = QSettings().value("files/secret").toByteArray();
        const QString error = filesRegister(secret, false);
        davLog(error.isEmpty() ? QString("registered again") : error);
    }
    return 0;
}

Q_DECL_EXPORT int main(int argc, char **argv)
{
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));
    signal(SIGPIPE, SIG_IGN); // the File Manager may hang up in the middle of a file
    bb::Application app(argc, argv);
    QCoreApplication::setOrganizationName("CloudBerry"); // as in main.cpp: the settings are shared
    QCoreApplication::setApplicationName("CloudBerry");
    const QByteArray secret = QSettings().value("files/secret").toByteArray();
    if (!QSettings().value("files/on").toBool() || secret.isEmpty())
        return 0;
    tlsHttpGlobalInit();
    bb::system::InvokeManager invoke; // takes the invocation that started us
    StoredAccounts *accounts = new StoredAccounts; // these live until the program ends
    DavServer *server = new DavServer(new CloudTree(accounts), secret);
    const QString error = server->open(kFilesPort);
    if (!error.isEmpty()) {
        davLog("service could not start: " + error);
        return 1;
    }
    davLog("service started, " + memoryLimitText());
    pthread_t thread;
    if (pthread_create(&thread, 0, &serveForEver, server) != 0)
        return 1;
    pthread_detach(thread);
    if (!filesRegistered() && pthread_create(&thread, 0, &registerAgain, 0) == 0)
        pthread_detach(thread);
    static const char *const entries[] = { "Dropbox", "iCloud", "MEGA" };
    for (size_t i = 0; i < sizeof entries / sizeof entries[0]; ++i)
        if (pthread_create(&thread, 0, &watchIcon, const_cast<char *>(entries[i])) == 0)
            pthread_detach(thread);
    const int result = bb::Application::exec();
    _exit(result); // the other threads still use what main() would destroy
}
