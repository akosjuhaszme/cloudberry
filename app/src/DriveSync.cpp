// SPDX-License-Identifier: MIT
#include "DriveSync.h"
#include "SyncLock.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QSettings>
#include <QSet>
#include <QTextStream>
#include <QtAlgorithms>

namespace {

struct StateEntry {
    qint64 size;
    qint64 mtime;    // local modification time (s) after the last sync
    QString handle;  // MEGA node the copy came from / went to
};

typedef QHash<QString, StateEntry> State;

State loadState(const QString &path)
{
    State st;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return st;
    QTextStream in(&f);
    in.setCodec("UTF-8");
    while (!in.atEnd()) {
        const QStringList p = in.readLine().split('\t');
        if (p.size() != 4)
            continue;
        StateEntry e;
        e.size = p.at(1).toLongLong();
        e.mtime = p.at(2).toLongLong();
        e.handle = p.at(3);
        st.insert(p.at(0), e);
    }
    return st;
}

void saveState(const QString &path, const State &st)
{
    QFile f(path + ".new");
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    QTextStream out(&f);
    out.setCodec("UTF-8");
    for (State::const_iterator it = st.constBegin(); it != st.constEnd(); ++it)
        out << it.key() << '\t' << it.value().size << '\t' << it.value().mtime << '\t' << it.value().handle << '\n';
    out.flush();
    f.close();
    QFile::remove(path);
    QFile::rename(path + ".new", path);
}

StateEntry localEntry(const QString &file, const QString &handle)
{
    const QFileInfo fi(file);
    StateEntry e;
    e.size = fi.size();
    e.mtime = fi.lastModified().toTime_t();
    e.handle = handle;
    return e;
}

bool sameLocal(const StateEntry &a, const QString &file)
{
    const QFileInfo fi(file);
    return fi.exists() && fi.size() == a.size && qint64(fi.lastModified().toTime_t()) == a.mtime;
}

// MEGA names may contain characters the phone's file system dislikes.
QString safeName(const QString &name)
{
    QString n = name;
    n.replace('/', '_');
    n.replace(QChar(0), '_');
    if (n == "." || n == ".." || n.isEmpty())
        n = "_" + n;
    return n;
}

struct Tree {
    QHash<QString, int> index;                 // handle -> position in nodes
    QHash<QString, QList<int> > children;      // handle -> child positions
    QString root;                              // Cloud Drive
};

QString relPath(const QList<MegaNode> &nodes, const Tree &t, const QString &handle)
{
    QStringList parts;
    QString h = handle;
    for (int guard = 0; guard < 100 && t.index.contains(h) && h != t.root; ++guard) {
        const MegaNode &n = nodes.at(t.index.value(h));
        parts.prepend(safeName(n.name));
        h = n.parent;
    }
    if (h != t.root)
        return QString(); // not inside the Cloud Drive (Rubbish bin, Inbox)
    return parts.join("/");
}

} // namespace

static void driveSync(DriveJob *job, const QList<MegaNode> &nodes);
static void cameraUpload(DriveJob *job, const QList<MegaNode> &nodes);

QString DriveJob::summary() const
{
    if (!error.isEmpty())
        return error;
    QString s = QObject::tr("%1 downloaded, %2 uploaded").arg(downloaded).arg(uploaded);
    if (camera)
        s += QObject::tr(", %1 camera pictures").arg(cameraUploaded);
    if (conflicts > 0)
        s += QObject::tr(", %1 changed on both sides (both copies kept)").arg(conflicts);
    if (tooBig > 0)
        s += QObject::tr(", %1 large files left for the open app").arg(tooBig);
    if (failed > 0)
        s += QObject::tr(", %1 failed (%2)").arg(failed).arg(lastFailure);
    return s;
}

static QString drivePath()
{
    return QDir::homePath() + "/drive-state.txt";
}

QSet<QString> driveKnownFiles()
{
    QSet<QString> out;
    const State st = loadState(drivePath());
    for (State::const_iterator it = st.constBegin(); it != st.constEnd(); ++it)
        out.insert(it.key());
    return out;
}

bool driveForget(const QString &rel)
{
    const QByteArray lock = (QDir::homePath() + "/sync.lock").toLocal8Bit();
    if (!syncLockAcquire(lock.constData()))
        return false;
    State st = loadState(drivePath());
    if (st.remove(rel) > 0)
        saveState(drivePath(), st);
    syncLockRelease(lock.constData());
    megaLog("drive: will upload a phone file again");
    return true;
}

void driveRun(DriveJob *job)
{
    const QByteArray lock = (QDir::homePath() + "/sync.lock").toLocal8Bit();
    if (!syncLockAcquire(lock.constData())) {
        job->error = QObject::tr("Another sync is running.");
        return;
    }
    QList<MegaNode> nodes;
    job->error = megaFetchNodes(job->session, &nodes);
    if (job->error.isEmpty()) {
        if (!job->offline.isEmpty())
            driveSync(job, nodes);
        if (job->camera && job->cancel == 0 && job->error.isEmpty())
            cameraUpload(job, nodes);
    }
    syncLockRelease(lock.constData());
    megaLog("sync: " + job->summary());
}

static void driveSync(DriveJob *job, const QList<MegaNode> &nodes)
{
    Tree t;
    for (int i = 0; i < nodes.size(); ++i) {
        t.index.insert(nodes.at(i).handle, i);
        t.children[nodes.at(i).parent].append(i);
        if (nodes.at(i).type == 2)
            t.root = nodes.at(i).handle;
    }
    const QDir root(QString::fromLatin1(kDriveRoot));
    if (!root.mkpath(".")) {
        job->error = QObject::tr("Cannot create %1.").arg(root.path());
        return;
    }
    State st = loadState(job->statePath);

    // 1. Collect remote files and folders that should be on the phone.
    QHash<QString, int> wantFiles;     // rel path -> node position
    QHash<QString, QString> folders;   // rel path -> handle (marked folders and below)
    QList<QString> stack;
    for (int i = 0; i < job->offline.size(); ++i) {
        const QString h = job->offline.at(i);
        if (!t.index.contains(h))
            continue; // removed on MEGA: the phone copy stays
        const MegaNode &n = nodes.at(t.index.value(h));
        const QString rel = relPath(nodes, t, h);
        if (rel.isEmpty())
            continue;
        if (n.type == 0)
            wantFiles.insert(rel, t.index.value(h));
        else if (n.type == 1)
            stack << h;
    }
    while (!stack.isEmpty()) {
        const QString h = stack.takeLast();
        const QString rel = relPath(nodes, t, h);
        if (folders.contains(rel))
            continue;
        folders.insert(rel, h);
        const QList<int> kids = t.children.value(h);
        for (int k = 0; k < kids.size(); ++k) {
            const MegaNode &c = nodes.at(kids.at(k));
            const QString crel = rel + "/" + safeName(c.name);
            if (c.type == 1)
                stack << c.handle;
            else if (c.type == 0 && !wantFiles.contains(crel))
                wantFiles.insert(crel, kids.at(k));
        }
    }

    // 2. MEGA -> phone.
    for (QHash<QString, int>::const_iterator it = wantFiles.constBegin(); it != wantFiles.constEnd(); ++it) {
        if (job->cancel != 0)
            break;
        const QString rel = it.key();
        const MegaNode &n = nodes.at(it.value());
        const QString local = root.filePath(rel);
        const bool known = st.contains(rel);
        const bool exists = QFileInfo(local).exists();
        const bool localEdited = exists && known && !sameLocal(st.value(rel), local);
        const bool remoteChanged = known && st.value(rel).handle != n.handle;
        bool fetch = false;
        if (!exists && !known)
            fetch = true;                                   // new on MEGA
        else if (!exists && known)
            ++job->skipped;                                 // deleted on the phone: leave it
        else if (exists && known && remoteChanged && !localEdited)
            fetch = true;                                   // changed on MEGA, phone copy untouched
        else if (exists && !known) {
            st.insert(rel, localEntry(local, n.handle));    // already there (e.g. copied by hand)
        } else if (localEdited) {
            if (job->maxBytes > 0 && QFileInfo(local).size() > job->maxBytes) {
                ++job->tooBig;
                continue;
            }
            QString uploadPath = local;
            if (remoteChanged) {
                // Changed on both sides: keep both. The phone's copy gets a new
                // name and is uploaded as a separate file; MEGA's copy is
                // downloaded under the original name.
                const QFileInfo fi(local);
                const QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd hhmm");
                const QString base = fi.completeBaseName() + QString(" (phone %1)").arg(stamp);
                uploadPath = fi.dir().filePath(fi.suffix().isEmpty() ? base : base + "." + fi.suffix());
                if (!QFile::rename(local, uploadPath)) {
                    ++job->failed;
                    job->lastFailure = n.name + ": " + QObject::tr("could not keep the phone's copy");
                    continue;
                }
                ++job->conflicts;
            }
            job->setCurrent(QFileInfo(uploadPath).fileName());
            job->progress = 0;
            QString handle;
            // Same file on both sides: a new MEGA version (the old one is kept
            // as a version). Conflict: a separate new file next to it.
            const QString err = megaUpload(job->session, uploadPath, n.parent, &job->progress, &job->cancel,
                                           &handle, remoteChanged ? QString() : n.handle);
            if (!err.isEmpty()) {
                ++job->failed;
                job->lastFailure = QFileInfo(uploadPath).fileName() + ": " + err;
                continue;
            }
            ++job->uploaded;
            if (remoteChanged) {
                const QString crel = rel.left(rel.lastIndexOf('/') + 1) + QFileInfo(uploadPath).fileName();
                st.insert(crel, localEntry(uploadPath, handle));
                fetch = true; // now bring MEGA's version under the original name
            } else {
                st.insert(rel, localEntry(local, handle));
                saveState(job->statePath, st);
                continue;
            }
        }
        if (!fetch)
            continue;
        if (job->maxBytes > 0 && n.size > job->maxBytes) {
            ++job->tooBig;
            continue;
        }
        QDir().mkpath(QFileInfo(local).path());
        job->setCurrent(n.name);
        job->progress = 0;
        const QString err = megaDownload(job->session, n, local, &job->progress, &job->cancel);
        if (err.isEmpty()) {
            st.insert(rel, localEntry(local, n.handle));
            ++job->downloaded;
        } else {
            ++job->failed;
            job->lastFailure = n.name + ": " + err;
        }
        saveState(job->statePath, st);
    }

    // 3. phone -> MEGA: new files inside marked folders.
    QStringList folderRels = folders.keys();
    qSort(folderRels); // parents before children
    for (int f = 0; f < folderRels.size() && job->cancel == 0; ++f) {
        const QString frel = folderRels.at(f);
        const QDir dir(root.filePath(frel));
        if (!dir.exists())
            continue;
        const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
        for (int e = 0; e < entries.size() && job->cancel == 0; ++e) {
            const QFileInfo fi = entries.at(e);
            const QString rel = frel + "/" + fi.fileName();
            if (fi.isDir()) {
                if (folders.contains(rel))
                    continue;
                // New folder made on the phone: create it on MEGA, then visit it.
                QString handle;
                const QString err = megaCreateFolder(job->session, folders.value(frel), fi.fileName(), &handle);
                if (err.isEmpty()) {
                    folders.insert(rel, handle);
                    folderRels.append(rel); // its files are handled later in this loop
                } else {
                    ++job->failed;
                    job->lastFailure = fi.fileName() + ": " + err;
                }
                continue;
            }
            if (fi.fileName().endsWith(".part") || wantFiles.contains(rel) || st.contains(rel))
                continue; // on MEGA already, or deleted there (never uploaded again)
            if (job->maxBytes > 0 && fi.size() > job->maxBytes) {
                ++job->tooBig;
                continue;
            }
            job->setCurrent(fi.fileName());
            job->progress = 0;
            QString handle;
            const QString err = megaUpload(job->session, fi.filePath(), folders.value(frel),
                                           &job->progress, &job->cancel, &handle);
            if (err.isEmpty()) {
                st.insert(rel, localEntry(fi.filePath(), handle));
                ++job->uploaded;
            } else {
                ++job->failed;
                job->lastFailure = fi.fileName() + ": " + err;
            }
            saveState(job->statePath, st);
        }
    }
    saveState(job->statePath, st);
    job->setCurrent(QString());
}

// New pictures and videos from the phone's camera go to "Camera Uploads" in
// the Cloud Drive (created if missing). Add-only: nothing is deleted.
static void cameraUpload(DriveJob *job, const QList<MegaNode> &nodes)
{
    QString root, target;
    for (int i = 0; i < nodes.size(); ++i)
        if (nodes.at(i).type == 2)
            root = nodes.at(i).handle;
    for (int i = 0; i < nodes.size() && target.isEmpty(); ++i)
        if (nodes.at(i).type == 1 && nodes.at(i).parent == root && nodes.at(i).name == QString::fromLatin1(kCameraFolder))
            target = nodes.at(i).handle;
    QSet<QString> done;
    {
        QFile f(job->cameraStatePath);
        if (f.open(QIODevice::ReadOnly)) {
            QTextStream in(&f);
            in.setCodec("UTF-8");
            while (!in.atEnd()) {
                const QString line = in.readLine();
                if (!line.isEmpty())
                    done.insert(line);
            }
        }
    }
    const QDir dir(QString::fromLatin1(kCameraDir));
    const QFileInfoList files = dir.entryInfoList(QDir::Files, QDir::Time | QDir::Reversed);
    const qint64 now = QDateTime::currentDateTime().toTime_t();
    for (int i = 0; i < files.size() && job->cancel == 0; ++i) {
        const QFileInfo fi = files.at(i);
        const qint64 mtime = fi.lastModified().toTime_t();
        if (mtime < job->cameraSince || done.contains(fi.fileName()) || fi.fileName().startsWith('.'))
            continue;
        if (now - mtime < 15)
            continue; // may still be being written
        if (job->maxBytes > 0 && fi.size() > job->maxBytes) {
            ++job->tooBig;
            continue;
        }
        if (target.isEmpty()) {
            const QString err = megaCreateFolder(job->session, root, QString::fromLatin1(kCameraFolder), &target);
            if (!err.isEmpty()) {
                ++job->failed;
                job->lastFailure = QString::fromLatin1(kCameraFolder) + ": " + err;
                return;
            }
        }
        job->setCurrent(fi.fileName());
        job->progress = 0;
        QString handle;
        const QString err = megaUpload(job->session, fi.filePath(), target, &job->progress, &job->cancel, &handle);
        if (!err.isEmpty()) {
            ++job->failed;
            job->lastFailure = fi.fileName() + ": " + err;
            continue;
        }
        ++job->cameraUploaded;
        QFile f(job->cameraStatePath);
        if (f.open(QIODevice::Append)) {
            f.write(fi.fileName().toUtf8() + "\n");
            f.close();
        }
    }
    job->setCurrent(QString());
}

static QString runRoot(const QString &script)
{
    QProcess proc;
    proc.start("/bin/__root");
    if (!proc.waitForStarted(5000))
        return QObject::tr("Root is not available (/bin/__root: %1).").arg(proc.errorString());
    proc.write(script.toUtf8());
    proc.closeWriteChannel();
    if (!proc.waitForFinished(15000))
        return QObject::tr("The root command did not finish.");
    const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    megaLog("root: exit " + QString::number(proc.exitCode()) + (err.isEmpty() ? QString() : " " + err.left(200)));
    return proc.exitCode() == 0 ? QString() : QObject::tr("The root command failed: %1").arg(err.left(200));
}

static bool oldLink()
{
    const QFileInfo link(QString::fromLatin1(kDriveOldPublic));
    return link.isSymLink() && link.symLinkTarget() == QString::fromLatin1(kDriveRoot);
}

static QString withoutEntry()
{
    QString script = QString("rm -f %1 %2\nif [ -L %3 ]; then rm -f %3; fi\n")
        .arg(QString::fromLatin1(kDriveOldPps), QString::fromLatin1(kDrivePps), QString::fromLatin1(kDrivePublic));
    if (oldLink())
        script += QString("rm -f %1\n").arg(QString::fromLatin1(kDriveOldPublic));
    return script;
}

QString driveRegister()
{
    QDir().mkpath(QString::fromLatin1(kDriveRoot));
    const QString script = withoutEntry() + QString(
        "if [ ! -e %2 ] && [ ! -L %2 ]; then ln -s %1 %2; fi\n"
        "cat > %3 <<'EOF'\n"
        "name::MEGA offline\n"
        "display_label::MEGA offline\n"
        "mount::%1\n"
        "public::%2\n"
        "online::true\n"
        "perimeter::personal\n"
        "pausable::false\n"
        "pinnable::false\n"
        "supports_extended_provider_data::false\n"
        "EOF\n"
        "test -f %3\n")
        .arg(QString::fromLatin1(kDriveRoot), QString::fromLatin1(kDrivePublic), QString::fromLatin1(kDrivePps));
    return runRoot(script);
}

QString driveUnregister()
{
    // Only the File Manager entry and the link go; the copies on the phone stay.
    return runRoot(withoutEntry());
}

bool driveRegistered()
{
    // The link survives a restart of the phone, the File Manager's own entry (PPS) does not.
    return QFileInfo(QString::fromLatin1(kDrivePublic)).isSymLink() && QFileInfo(QString::fromLatin1(kDrivePps)).exists();
}

bool driveWanted()
{
    // Switching the drive off removes the link, so the link says what the user wants.
    return QFileInfo(QString::fromLatin1(kDrivePublic)).isSymLink() || oldLink();
}

bool driveRestore()
{
    if (!driveWanted() || driveRegistered())
        return false;
    const QString error = driveRegister();
    const bool back = error.isEmpty() && driveRegistered();
    megaLog(back ? QString("drive: shown in the File Manager again")
                 : "drive: could not be shown in the File Manager again: " + (error.isEmpty() ? QString("no entry") : error));
    return back;
}

DriveJob *driveJobFromSettings(QSettings &settings)
{
    settings.sync();
    MegaSession session;
    session.sid = settings.value("session/sid").toString();
    session.masterKey = QByteArray::fromBase64(settings.value("session/key").toByteArray());
    session.userHandle = settings.value("session/user").toString();
    const QStringList offline = settings.value("drive/offline").toStringList();
    const bool camera = settings.value("camera/on", false).toBool();
    if (session.sid.isEmpty() || session.masterKey.size() != 16 || (offline.isEmpty() && !camera))
        return 0;
    DriveJob *job = new DriveJob;
    job->session = session;
    job->offline = offline;
    job->statePath = drivePath();
    job->camera = camera;
    job->cameraSince = settings.value("camera/since").toLongLong();
    job->cameraStatePath = QDir::homePath() + "/camera-state.txt";
    return job;
}
