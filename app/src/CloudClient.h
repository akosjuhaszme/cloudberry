// SPDX-License-Identifier: MIT
#ifndef CLOUDCLIENT_H
#define CLOUDCLIENT_H

#include "CloudService.h"

#include <QFutureWatcher>
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

class CodePage;
namespace bb { namespace system { class InvokeManager; } }

// The page for Dropbox and iCloud Drive: sign in, browse, download. It shows one of the
// two at a time; downloads of the other go on. MEGA has its own class, MegaClient.
class CloudClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString service READ service NOTIFY changed) // "dropbox" or "icloud"
    Q_PROPERTY(QString serviceName READ serviceName NOTIFY changed)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString folderTitle READ folderTitle NOTIFY changed)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY changed)
    // Each item: { index, title, description, folder }
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    // Dropbox: the address to open, while a sign-in waits for its code.
    Q_PROPERTY(bool hasAppKey READ hasAppKey NOTIFY changed)
    Q_PROPERTY(QString authUrl READ authUrl NOTIFY changed)
    Q_PROPERTY(QString authImage READ authImage NOTIFY changed)
    // True if authImage leads to the page that the phone itself serves (CodePage).
    Q_PROPERTY(bool authLocal READ authLocal NOTIFY changed)
    // iCloud: Apple waits for the six-digit code.
    Q_PROPERTY(bool needCode READ needCode NOTIFY changed)
    Q_PROPERTY(QString account READ account NOTIFY changed)
    Q_PROPERTY(bool downloading READ downloading NOTIFY downloadChanged)
    Q_PROPERTY(QString downloadText READ downloadText NOTIFY downloadChanged)
    Q_PROPERTY(bool canOpenLast READ canOpenLast NOTIFY downloadChanged)

public:
    explicit CloudClient(QObject *parent = 0);

    QString service() const { return serviceId(m_current); }
    QString serviceName() const { return m_current == Icloud ? "iCloud Drive" : "Dropbox"; }
    bool signedIn() const { return side().signedIn; }
    bool busy() const { return m_job != 0; }
    QString status() const { return side().status; }
    QString folderTitle() const;
    bool canGoUp() const { return side().path.size() > 1; }
    QVariantList items() const;
    bool hasAppKey() const { return !appKey().isEmpty(); }
    QString authUrl() const { return m_authUrl; }
    QString authImage() const { return m_authImage; }
    bool authLocal() const { return m_authLocal; }
    bool needCode() const { return m_current == Icloud && !m_appleSignIn.isEmpty(); }
    QString account() const { return m_settings.value("icloud/account").toString(); }
    bool downloading() const { return m_download != 0; }
    QString downloadText() const { return m_downloadText; }
    bool canOpenLast() const { return !m_lastDownload.isEmpty() && !m_download; }

    Q_INVOKABLE void show(const QString &service); // when its page opens
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openFolder(int index);
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void downloadMany(const QVariantList &indexes);
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void openLast();
    Q_INVOKABLE void signOut();

    Q_INVOKABLE void setAppKey(const QString &key);
    Q_INVOKABLE void startDropbox();
    Q_INVOKABLE void openAuthUrl();
    Q_INVOKABLE void shareAuthUrl();
    Q_INVOKABLE void showDirectCode(); // the other device is not on this Wi-Fi
    Q_INVOKABLE void pasteDropboxCode();
    Q_INVOKABLE void finishDropbox(const QString &code);

    Q_INVOKABLE void signInApple(const QString &account, const QString &password);
    Q_INVOKABLE void appleCode(const QString &code);
    Q_INVOKABLE void appleNewCode();
    Q_INVOKABLE void appleSms();
    Q_INVOKABLE void cancelSignIn();

Q_SIGNALS:
    void changed();
    void itemsChanged();
    void downloadChanged();

private Q_SLOTS:
    void onJobDone();
    void onDownloadDone();
    void onProgressTick();
    void onShareArmed();
    void onOpenAnswered();
    void onCodeArrived(const QString &code);
    void onForeground();

private:
    enum Service { Dropbox, Icloud, Services };
    enum Task { List, SignOut, DropboxCode, AppleSignIn, AppleCode, AppleNewCode, AppleSms };
    struct Folder {
        CloudEntry self;
        QList<CloudEntry> entries;
        bool loaded;
        Folder() : loaded(false) {}
    };
    struct Side {
        bool signedIn;
        int session; // counts sign-ins and sign-outs: answers for an older one are dropped
        QVariantMap state;
        QString status;
        QList<Folder> path; // the open folder is the last one
        Side() : signedIn(false), session(0) {}
    };
    struct Job {
        Service service;
        Task task;
        int session, outcome;
        QVariantMap before, state;
        QString error, account, password, code, verifier, key;
        CloudEntry folder;
        QList<CloudEntry> entries;
        bool signInAgain;
        Job() : session(0), outcome(0), signInAgain(false) {}
    };
    struct Download {
        Service service;
        int session;
        QVariantMap before, state;
        CloudEntry file;
        QString path, error;
        bool signInAgain;
        QAtomicInt progress, cancel;
        Download() : session(0), signInAgain(false) {}
    };
    struct Waiting { Service service; int session; CloudEntry file; };

    static QString serviceId(Service s) { return s == Icloud ? "icloud" : "dropbox"; }
    static CloudService *create(Service s, CloudHttp *http, const QVariantMap &state);
    static void runJob(Job *job);
    static void runDownload(Download *job);
    Side &side() { return m_sides[m_current]; }
    const Side &side() const { return m_sides[m_current]; }
    QString appKey() const;
    Job *newJob(Task task);
    void start(Job *job);
    void load(bool again);
    void say(Service s, const QString &text);
    void adopt(Service s, int session, const QVariantMap &before, const QVariantMap &state);
    void endSession(Service s, const QString &text);
    void endAppleSignIn();
    void endDropboxSignIn();
    void showAuth(const QString &url);
    void drawQr(const QString &text);
    void askApple(Task task, const QString &text);
    void nextDownload();
    QString prefix() const;

    QSettings m_settings;
    Service m_current;
    Side m_sides[Services];
    Job *m_job;
    QFutureWatcher<void> m_jobWatcher;
    Download *m_download;
    QFutureWatcher<void> m_downloadWatcher;
    QList<Waiting> m_queue;
    int m_total, m_done, m_failed;
    QString m_downloadText, m_lastDownload, m_lastError;
    QTimer m_progressTimer;
    QString m_authUrl, m_authImage;
    CodePage *m_codePage;
    bool m_authLocal;
    QString m_waitingCode;  // came from the page while another job ran
    bool m_inBrowser;       // Dropbox was opened in this phone's browser
    QString m_clipBefore;   // what was on the clipboard then
    QVariantMap m_appleSignIn; // the unfinished sign-in
    QString m_applePassword;   // kept in memory until the code is entered
    bb::system::InvokeManager *m_invoke;
};

#endif
