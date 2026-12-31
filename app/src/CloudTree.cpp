// SPDX-License-Identifier: MIT
#include "CloudTree.h"

#include <QMutexLocker>
#include <QSet>

#include <time.h>

static const uint kFresh = 30;      // seconds a folder is shown again without asking
static const uint kForLookup = 600; // seconds a folder is good enough to find an item in it
static const uint kAny = 0xffffffffu;
static const int kMaxEntries = 4000; // kept in memory per account

static uint now()
{
    return uint(time(0));
}

// Names as the phone can show them; two items of one folder may have the same name in the cloud.
static void makeNamesUsable(QList<CloudEntry> *entries)
{
    QSet<QString> used;
    for (int i = 0; i < entries->size(); ++i) {
        CloudEntry &e = (*entries)[i];
        e.name.replace('/', '_').replace(QChar(0), '_');
        if (e.name.isEmpty() || e.name == "." || e.name == "..")
            e.name = "_" + e.name;
        const int dot = e.folder ? -1 : e.name.lastIndexOf('.');
        const QString base = dot > 0 ? e.name.left(dot) : e.name, ending = dot > 0 ? e.name.mid(dot) : QString();
        for (int n = 2; used.contains(e.name); ++n)
            e.name = base + " (" + QString::number(n) + ")" + ending;
        used.insert(e.name);
    }
}

static DavItem toItem(const CloudEntry &e)
{
    DavItem item;
    item.name = e.name;
    item.folder = e.folder;
    item.size = e.size;
    item.time = e.time;
    item.tag = e.id + "-" + QString::number(e.size) + "-" + QString::number(e.time.isValid() ? e.time.toTime_t() : 0);
    return item;
}

CloudTree::CloudTree(CloudAccounts *accounts) : m_accounts(accounts), m_checked(0)
{
}

CloudTree::~CloudTree()
{
    for (int a = 0; a < CloudAccounts::Count; ++a)
        delete m_sides[a].service;
}

// The number of a signed-in account, or -1. Notices when the user signs in or out in the app.
int CloudTree::account(const QString &name)
{
    QMutexLocker lock(&m_mx);
    if (m_checked != now()) {
        m_checked = now();
        for (int a = 0; a < CloudAccounts::Count; ++a) {
            const QString stamp = m_accounts->stamp(a);
            if (stamp != m_sides[a].stamp) {
                m_sides[a].stamp = stamp;
                m_sides[a].folders.clear();
            }
        }
    }
    for (int a = 0; a < CloudAccounts::Count; ++a)
        if (!m_sides[a].stamp.isEmpty() && m_accounts->name(a) == name)
            return a;
    return -1;
}

bool CloudTree::cached(int a, const QString &key, uint maxAge, QList<CloudEntry> *entries)
{
    QMutexLocker lock(&m_mx);
    const QHash<QString, Listing>::const_iterator it = m_sides[a].folders.constFind(key);
    if (it == m_sides[a].folders.constEnd() || (maxAge != kAny && now() - it.value().when > maxAge))
        return false;
    *entries = it.value().entries;
    return true;
}

void CloudTree::keep(int a, const QString &key, const QList<CloudEntry> &entries)
{
    QMutexLocker lock(&m_mx);
    QHash<QString, Listing> &folders = m_sides[a].folders;
    folders.remove(key);
    int total = entries.size();
    for (QHash<QString, Listing>::const_iterator it = folders.constBegin(); it != folders.constEnd(); ++it)
        total += it.value().entries.size() + 1;
    while (total > kMaxEntries && !folders.isEmpty()) { // the oldest go first
        QHash<QString, Listing>::iterator oldest = folders.begin();
        for (QHash<QString, Listing>::iterator it = folders.begin(); it != folders.end(); ++it)
            if (it.value().when < oldest.value().when)
                oldest = it;
        total -= oldest.value().entries.size() + 1;
        folders.erase(oldest);
    }
    Listing l;
    l.entries = entries;
    l.when = now();
    folders.insert(key, l);
}

void CloudTree::forget(int a, const QStringList &path)
{
    QMutexLocker lock(&m_mx);
    m_sides[a].folders.remove(path.join("/"));
}

int CloudTree::folder(int a, const QStringList &path, uint maxAge, QList<CloudEntry> *entries)
{
    const QString key = path.join("/"); // names hold no slash
    if (cached(a, key, maxAge, entries))
        return 200;
    // All requests to the internet wait for each other, so during a download an old list is better than none.
    if (int(m_accounts->sending) != 0 && cached(a, key, kAny, entries))
        return 200;
    CloudEntry self;
    if (!path.isEmpty()) {
        const int status = entry(a, path, &self);
        if (status != 200)
            return status;
        if (!self.folder)
            return 404;
    }
    Side &side = m_sides[a];
    QMutexLocker lock(&side.net);
    if (cached(a, key, maxAge, entries)) // another request has just loaded it
        return 200;
    QString stamp;
    {
        QMutexLocker l(&m_mx);
        stamp = side.stamp;
    }
    if (stamp.isEmpty())
        return 404;
    if (!side.service || side.opened != stamp) {
        delete side.service;
        side.service = m_accounts->open(a, 0);
        side.opened = stamp;
    }
    if (!side.service)
        return 503;
    QList<CloudEntry> all;
    const QString error = side.service->list(self, &all);
    if (!error.isEmpty()) {
        davLog(m_accounts->name(a) + ": " + error);
        return cached(a, key, kAny, entries) ? 200 : 503;
    }
    entries->clear();
    for (int i = 0; i < all.size(); ++i)
        if (all.at(i).folder || all.at(i).canDownload)
            entries->append(all.at(i));
    makeNamesUsable(entries);
    keep(a, key, *entries);
    return 200;
}

int CloudTree::entry(int a, const QStringList &path, CloudEntry *found)
{
    const QStringList parent = path.mid(0, path.size() - 1);
    for (int attempt = 0; attempt < 2; ++attempt) {
        QList<CloudEntry> entries;
        // Not in the kept list: it may be new.
        const int status = folder(a, parent, attempt ? kFresh : kForLookup, &entries);
        if (status != 200)
            return status;
        for (int i = 0; i < entries.size(); ++i)
            if (entries.at(i).name == path.last()) {
                *found = entries.at(i);
                return 200;
            }
    }
    return 404;
}

int CloudTree::find(const QStringList &path, DavItem *item)
{
    if (path.isEmpty()) {
        item->folder = true;
        return 200;
    }
    const int a = account(path.first());
    if (a < 0)
        return 404;
    if (path.size() == 1) {
        item->folder = true;
        item->name = path.first();
        return 200;
    }
    CloudEntry e;
    const int status = entry(a, path.mid(1), &e);
    if (status == 200)
        *item = toItem(e);
    return status;
}

int CloudTree::list(const QStringList &path, QList<DavItem> *items)
{
    if (path.isEmpty()) {
        for (int a = 0; a < CloudAccounts::Count; ++a) {
            DavItem item;
            item.name = m_accounts->name(a);
            item.folder = true;
            if (account(item.name) >= 0)
                items->append(item);
        }
        return 200;
    }
    const int a = account(path.first());
    if (a < 0)
        return 404;
    QList<CloudEntry> entries;
    const int status = folder(a, path.mid(1), kFresh, &entries);
    for (int i = 0; status == 200 && i < entries.size(); ++i)
        items->append(toItem(entries.at(i)));
    return status;
}

struct Guarded {
    TlsSink sink;
    void *ctx;
    const StreamInfo *info;
};

static bool guardedSink(const char *data, size_t len, void *ctx)
{
    const Guarded *g = static_cast<const Guarded *>(ctx);
    return !g->info->package && g->sink(data, len, g->ctx);
}

bool CloudTree::send(const QStringList &path, TlsSink sink, void *sinkCtx)
{
    const int a = path.size() > 1 ? account(path.first()) : -1;
    CloudEntry e;
    if (a < 0 || entry(a, path.mid(1), &e) != 200 || e.folder)
        return false;
    // Its own service object, so that folders can be listed meanwhile.
    Side &side = m_sides[a];
    QVariantMap before;
    QString opened;
    CloudService *service;
    {
        QMutexLocker lock(&side.net);
        if (side.service)
            before = side.service->state();
        opened = side.opened;
        service = m_accounts->open(a, before.isEmpty() ? 0 : &before);
    }
    if (!service)
        return false;
    StreamInfo info;
    const Guarded guarded = { sink, sinkCtx, &info };
    m_accounts->sending.fetchAndAddOrdered(1);
    const QString error = service->stream(e, guardedSink, const_cast<Guarded *>(&guarded), &info);
    m_accounts->sending.fetchAndAddOrdered(-1);
    const QVariantMap after = service->state();
    delete service;
    if (after != before && !after.isEmpty()) { // the session was renewed on the way
        QMutexLocker lock(&side.net);
        if (side.service && side.opened == opened && side.service->state() == before) {
            delete side.service;
            side.service = m_accounts->open(a, &after);
        }
    }
    if (error.isEmpty())
        return true;
    davLog(m_accounts->name(a) + ": " + (info.package ? QObject::tr("this document is a folder inside; download it in the app") : error));
    forget(a, path.mid(1, path.size() - 2)); // the file may have changed since the folder was listed
    return false;
}
