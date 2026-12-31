// SPDX-License-Identifier: MIT
#ifndef CLOUDTREE_H
#define CLOUDTREE_H

#include "CloudService.h"
#include "DavServer.h"

#include <QHash>
#include <QMutex>

// The accounts that CloudTree shows; replaced by fake ones in the host tests.
class CloudAccounts
{
public:
    enum { Count = 3 };
    virtual ~CloudAccounts() {}
    virtual QString name(int account) const = 0;
    // Changes with the session; empty while signed out.
    virtual QString stamp(int account) = 0;
    // A service with the stored session, or with this one. To be deleted by the caller.
    virtual CloudService *open(int account, const QVariantMap *state) = 0;

    QAtomicInt sending; // files being sent now
};

// All signed-in accounts as one tree: /MEGA/..., /Dropbox/..., /iCloud Drive/...
// Folders are asked for when they are opened and kept for a short time.
class CloudTree : public DavTree
{
public:
    explicit CloudTree(CloudAccounts *accounts);
    virtual ~CloudTree();

    virtual int find(const QStringList &path, DavItem *item);
    virtual int list(const QStringList &path, QList<DavItem> *items);
    virtual bool send(const QStringList &path, TlsSink sink, void *sinkCtx);

private:
    struct Listing {
        QList<CloudEntry> entries;
        uint when;
    };
    struct Side {
        QMutex net;            // held while the service is used
        CloudService *service; // guarded by net
        QString opened;        // stamp of the session that service uses; guarded by net
        QString stamp;         // guarded by m_mx, like the rest
        QHash<QString, Listing> folders;
        Side() : service(0) {}
    };

    int account(const QString &name);
    int folder(int a, const QStringList &path, uint maxAge, QList<CloudEntry> *entries);
    int entry(int a, const QStringList &path, CloudEntry *found);
    bool cached(int a, const QString &key, uint maxAge, QList<CloudEntry> *entries);
    void keep(int a, const QString &key, const QList<CloudEntry> &entries);
    void forget(int a, const QStringList &path);

    CloudAccounts *m_accounts;
    QMutex m_mx;
    uint m_checked; // when the stamps were read
    Side m_sides[CloudAccounts::Count];
};

#endif
