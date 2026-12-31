// SPDX-License-Identifier: MIT
#ifndef ICLOUDDRIVE_H
#define ICLOUDDRIVE_H

#include "AppleSession.h"

// iCloud Drive over the web services of icloud.com, see AppleSession.
class IcloudDrive : public CloudService
{
public:
    IcloudDrive(CloudHttp *http, const QVariantMap &state) : m_session(http, state) {}

    virtual QString list(const CloudEntry &folder, QList<CloudEntry> *entries);
    virtual QString stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info);
    virtual QString download(const CloudEntry &file, QString *path, QAtomicInt *progress, QAtomicInt *cancel);
    virtual QVariantMap state() const { return m_session.state(); }

private:
    QString ready();
    QString errorText(const AppleSession::Reply &r);

    AppleSession m_session;
};

#endif
