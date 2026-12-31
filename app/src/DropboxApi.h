// SPDX-License-Identifier: MIT
#ifndef DROPBOXAPI_H
#define DROPBOXAPI_H

#include "CloudService.h"

// Dropbox's public HTTP API. Signing in is OAuth 2 with PKCE and without a redirect:
// the user allows the app on dropbox.com and types the code shown there. The app key
// is no secret; there is no app secret in the app.
class DropboxApi : public CloudService
{
public:
    DropboxApi(CloudHttp *http, const QVariantMap &state) : m_http(http), m_state(state) {}

    // A new sign-in. Keep *verifier until the code is there.
    static QString authorizeUrl(const QString &appKey, QString *verifier);
    QString signIn(const QString &appKey, const QString &code, const QString &verifier);
    QString signOut(); // ends the access on Dropbox's side too

    virtual QString list(const CloudEntry &folder, QList<CloudEntry> *entries);
    virtual QString stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info);
    virtual QString download(const CloudEntry &file, QString *path, QAtomicInt *progress, QAtomicInt *cancel);
    virtual QVariantMap state() const { return m_state; }

private:
    TlsHttpResult post(const char *host, const char *path, const char *type, const QByteArray &body,
                       const QByteArray &arg, TlsSink sink, void *sinkCtx);
    TlsHttpResult call(const char *host, const char *path, const QVariant &arg, TlsSink sink = 0, void *sinkCtx = 0);
    QString token(const QByteArray &form);
    QString refresh();
    QString errorText(const TlsHttpResult &r);

    CloudHttp *m_http;
    QVariantMap m_state; // key, refresh, access, until
};

#endif
