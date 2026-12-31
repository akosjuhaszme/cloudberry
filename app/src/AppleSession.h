// SPDX-License-Identifier: MIT
#ifndef APPLESESSION_H
#define APPLESESSION_H

#include "CloudService.h"

#include <QMap>
#include <QStringList>

// Signing in to iCloud. Apple has no public interface for iCloud Drive, so this uses
// the web services behind icloud.com with the user's own account. The protocol facts
// come from pyicloud (MIT); the code is from SyncBerry (app/src/IcloudClient.*).
// Blocking, for a worker thread.
class AppleSession
{
public:
    enum Outcome {
        Ok,
        NeedCode,    // the password was right, Apple wants the six-digit code
        SignInAgain, // the session has ended
        Failed       // may work later, see error()
    };
    struct Reply {
        int status;
        QByteArray body;
        QVariantMap json;               // the answer, or the first item if it is a list
        QString error;
        QMap<QString, QString> headers; // lower-case names, no cookies
        bool truncated, sized;          // see TlsHttpResult
        Reply() : status(0), truncated(false), sized(false) {}
        bool ok() const { return status >= 200 && status < 300; }
    };
    AppleSession(CloudHttp *http, const QVariantMap &state);

    // The password goes no further than this object: Apple gets a proof of it.
    Outcome signIn(const QString &appleId, const QString &password);
    // Shows a new code on the user's Apple devices; older ones end.
    Outcome newCode();
    // Asks for a text message instead of the code on the user's Apple devices.
    Outcome sendSms();
    // The password is needed again for some accounts, nothing is sent of it.
    Outcome submitCode(const QString &code, const QString &password);
    // Checks the session and renews its cookies if needed.
    Outcome open();

    // One call to a web service ("drivews" or "docws"); renews the cookies once if refused.
    Reply service(const char *method, const char *name, const QString &path, const QVariant &json);
    // A file's content, from the address that "docws" named.
    Reply content(const QString &url, TlsSink sink, void *sinkCtx);
    // True if Apple says that this account's data is closed to icloud.com (Advanced Data Protection).
    bool webAccessOff();

    // Everything needed to go on later, without the password. Keep it private:
    // it opens the account's iCloud data until the session ends.
    QVariantMap state() const { return m_state; }
    QString error() const { return m_error; }
    // The steps taken with Apple's answers ("signin/init 200"), for the log. Nothing private.
    QStringList trace() const { return m_trace; }

private:
    Reply send(const char *method, const QString &host, const QString &path, const QStringList &headers,
               const QByteArray &body, TlsSink sink = 0, void *sinkCtx = 0);
    Reply auth(const char *method, const QString &path, const QVariant &json, bool srp = false);
    Reply setup(const QString &path, const QVariant &json);
    Outcome fail(const QString &what, const Reply &r);
    Outcome accountLogin();
    Outcome trust();
    Outcome finish(const QString &password);
    Reply startSignIn(const QString &appleId, std::string *a);
    void note(const QString &path, const Reply &r);
    Outcome escrow(const QString &password);
    bool challenge(const Reply &r, const QString &user, const QString &password, const std::string &a, QVariantMap *proof);
    void keepCookies(const QString &host, const QString &line);
    QString cookiesFor(const QString &host) const;
    bool absorb(const QVariantMap &account);

    CloudHttp *m_http;
    QVariantMap m_state;
    QString m_error;
    QStringList m_trace;
};

#endif
