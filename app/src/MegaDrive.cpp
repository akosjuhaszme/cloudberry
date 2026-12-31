// SPDX-License-Identifier: MIT
#include "MegaDrive.h"

#include <QObject>

#include <time.h>

static const uint kKeepTree = 300; // seconds

void MegaDrive::setNodes(const QList<MegaNode> &nodes)
{
    m_children.clear();
    m_root.clear();
    for (int i = 0; i < nodes.size(); ++i) {
        const MegaNode &n = nodes.at(i);
        if (n.type == 2)
            m_root = n.handle;
        if (n.type != 0 && n.type != 1)
            continue;
        CloudEntry e;
        e.id = n.handle;
        e.name = n.name;
        e.folder = n.type == 1;
        e.time = QDateTime::fromTime_t(uint(n.timestamp)).toUTC();
        if (!e.folder) {
            e.size = n.size;
            e.canDownload = n.aesKey.size() == 16 && n.iv.size() == 8;
            e.more.insert("key", n.aesKey);
            e.more.insert("iv", n.iv);
        }
        m_children[n.parent].append(e);
    }
    m_loaded = uint(time(0));
}

QString MegaDrive::list(const CloudEntry &folder, QList<CloudEntry> *entries)
{
    m_signInAgain = false;
    const uint age = uint(time(0)) - m_loaded; // huge if the clock went back
    if (!m_loaded || (age > kKeepTree && int(*m_busy) == 0)) {
        QList<MegaNode> nodes;
        const QString error = megaFetchNodes(m_session, &nodes);
        if (!error.isEmpty())
            return error;
        setNodes(nodes);
    }
    *entries = m_children.value(folder.id.isEmpty() ? m_root : folder.id);
    return QString();
}

QString MegaDrive::stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info)
{
    MegaNode n;
    n.handle = file.id;
    n.aesKey = file.more.value("key").toByteArray();
    n.iv = file.more.value("iv").toByteArray();
    const QString error = megaStream(m_session, n, sink, sinkCtx);
    info->sized = error.isEmpty();
    return error;
}

QString MegaDrive::download(const CloudEntry &, QString *, QAtomicInt *, QAtomicInt *)
{
    return QObject::tr("Not available here."); // the app has its own MEGA download
}
