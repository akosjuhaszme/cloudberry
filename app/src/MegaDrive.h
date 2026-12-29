// SPDX-License-Identifier: MIT
#ifndef MEGADRIVE_H
#define MEGADRIVE_H

#include "CloudService.h"
#include "MegaApi.h"

#include <QHash>

// MEGA behind the same interface as Dropbox and iCloud Drive, read only, for the File
// Manager service. MEGA hands out its whole tree at once; it is kept for a few minutes.
class MegaDrive : public CloudService
{
public:
    // busy: not 0 while a file is being sent. A new tree would have to wait for that, so
    // the old one is used meanwhile.
    MegaDrive(const MegaSession &session, const QAtomicInt *busy) : m_session(session), m_busy(busy), m_loaded(0) {}

    // Everything the service needs from the nodes (also used by the tests).
    void setNodes(const QList<MegaNode> &nodes);

    virtual QString list(const CloudEntry &folder, QList<CloudEntry> *entries);
    virtual QString stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info);
    virtual QString download(const CloudEntry &file, QString *path, QAtomicInt *progress, QAtomicInt *cancel);
    virtual QVariantMap state() const { return QVariantMap(); }

private:
    MegaSession m_session;
    const QAtomicInt *m_busy;
    uint m_loaded; // when, 0: never
    QString m_root;
    QHash<QString, QList<CloudEntry> > m_children; // folder handle -> its content
};

#endif
