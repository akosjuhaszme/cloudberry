// SPDX-License-Identifier: MIT
#include "MegaApi.h"
#include "MegaCrypto.h"
#include "TlsHttp.h"

#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTime>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <bb/data/JsonDataAccess>
#include <time.h>
#include <unistd.h>

static const char *kApiHost = "g.api.mega.co.nz";
static const char *kCaFile = "app/native/assets/cacert.pem";
static QAtomicInt g_seq(int(time(0) % 100000) * 1000);

static std::string toStd(const QByteArray &b) { return std::string(b.constData(), b.size()); }
static QByteArray toQ(const std::string &s) { return QByteArray(s.data(), int(s.size())); }

QString megaErrorText(int code)
{
    switch (code) {
    case -2: return QObject::tr("MEGA refused the request (bad arguments).");
    case -3: return QObject::tr("MEGA is busy, try again.");
    case -4: return QObject::tr("Too many requests, wait a little.");
    case -9: return QObject::tr("Wrong e-mail or password.");
    case -11: return QObject::tr("Access denied.");
    case -15: return QObject::tr("The session expired, sign in again.");
    case -16: return QObject::tr("The account is blocked.");
    case -17: return QObject::tr("Over quota.");
    case -18: return QObject::tr("MEGA is temporarily unavailable.");
    case -26: return QObject::tr("Enter the 6-digit code from your authenticator app.");
    default: return QObject::tr("MEGA error %1.").arg(code);
    }
}

static const int kHashcashSeconds = 290; // MEGA's challenge is valid for about 5 minutes

// ---- Log (never holds the password, keys, session id or e-mail) ----
// Heap objects without destructors: the BB10 toolchain cannot register static destructors (__dso_handle).
static QMutex *const g_logMx = new QMutex;
static QStringList *const g_log = new QStringList;
static QAtomicInt g_logSerial(0);

void megaLog(const QString &line)
{
    QMutexLocker lock(g_logMx);
    g_log->prepend(QTime::currentTime().toString("hh:mm:ss") + " " + line);
    while (g_log->size() > 400)
        g_log->removeLast();
    g_logSerial.fetchAndAddOrdered(1);
}

QString megaLogText()
{
    QMutexLocker lock(g_logMx);
    return g_log->join("\n");
}

int megaLogSerial()
{
    return int(g_logSerial);
}

volatile int g_hashcashTriesRaw = 0;
QAtomicInt g_hashcashActive(0);
volatile int g_hashcashLevel = -1;
volatile int g_hashcashRound = 0;

void megaHashcashInfo(int *level, int *round)
{
    *level = g_hashcashLevel;
    *round = g_hashcashRound;
}

int megaHashcashProgress()
{
    return int(g_hashcashActive) ? g_hashcashTriesRaw : -1;
}

// "X-Hashcash: 1:<easiness>:<timestamp>:<b64 token>" (format from MEGA's SDK).
static bool parseHashcash(const std::string &headers, std::string *token, int *easiness)
{
    const QStringList lines = QString::fromLatin1(headers.c_str()).split("\r\n");
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i);
        if (!line.startsWith("x-hashcash:", Qt::CaseInsensitive))
            continue;
        const QStringList parts = line.mid(11).trimmed().split(':');
        if (parts.size() != 4 || parts.at(0) != "1" || parts.at(3).size() != 64)
            return false;
        bool ok = false;
        const int e = parts.at(1).toInt(&ok);
        if (!ok || e < 0 || e > 255)
            return false;
        *easiness = e;
        *token = toStd(parts.at(3).toLatin1());
        return true;
    }
    return false;
}

// One command; returns the command's answer, or an int error code in *err.
static QVariant apiCall(const QVariantMap &cmd, const QString &sid, int *err, QString *netError)
{
    *err = 0;
    QVariantList arr;
    arr << cmd;
    QByteArray body;
    bb::data::JsonDataAccess jda;
    jda.saveToBuffer(QVariant(arr), &body);
    std::string hashcashAnswer;
    std::string lastToken;
    int hashcashRounds = 0;
    int lastEasiness = -1;
    QString path;
    for (int attempt = 0; attempt < 6; ++attempt) {
        // A request answered with a proof of work is resent unchanged (same id),
        // as MEGA's SDK does; the challenge belongs to that request.
        if (hashcashAnswer.empty() || path.isEmpty()) {
            path = QString("/cs?id=%1").arg(g_seq.fetchAndAddOrdered(1));
            if (!sid.isEmpty())
                path += "&sid=" + sid;
        }
        std::vector<std::string> headers;
        headers.push_back("Content-Type: application/json");
        headers.push_back("User-Agent: CloudBerry/0.1 (BlackBerry 10)");
        if (!hashcashAnswer.empty())
            headers.push_back("X-Hashcash: " + hashcashAnswer);
        hashcashAnswer.clear();
        const QString cmdName = cmd.value("a").toString();
        megaLog(QString("-> %1 (request %2%3)").arg(cmdName).arg(path.section('=', 1, 1).section('&', 0, 0))
                    .arg(hashcashAnswer.empty() ? QString() : QString(", with check answer")));
        QTime clock;
        clock.start();
        const TlsHttpResult r = tlsHttpRequest("POST", kApiHost, std::string(), toStd(path.toLatin1()),
                                               headers, toStd(body), kCaFile, std::string(),
                                               std::string(), std::string(), 60000);
        if (!r.error.empty())
            megaLog(QString("<- %1 network error: %2").arg(cmdName, QString::fromUtf8(r.error.c_str())));
        else
            megaLog(QString("<- %1 HTTP %2, %3 bytes, %4 ms").arg(cmdName).arg(r.status).arg(r.body.size()).arg(clock.elapsed()));
        if (r.error.empty() && r.status == 402 && hashcashRounds >= 2) {
            int e = -1;
            std::string t;
            const bool again = parseHashcash(r.headers, &t, &e);
            megaLog(QString("402 again after %1 answers: %2").arg(hashcashRounds)
                        .arg(again ? QString("level %1, token %2...").arg(e).arg(QString::fromLatin1(t.substr(0, 8).c_str())) : QString("no X-Hashcash header")));
            *netError = QObject::tr("MEGA did not accept the anti-abuse check (command %1, level %2, %3 rounds, %4; same token: %5).")
                            .arg(cmd.value("a").toString()).arg(lastEasiness).arg(hashcashRounds)
                            .arg(again ? QObject::tr("new check level %1").arg(e) : QObject::tr("no new check"))
                            .arg(again && t == lastToken ? "yes" : "no");
            return QVariant();
        }
        if (r.error.empty() && r.status == 402) {
            // MEGA asks for a proof of work before it accepts the command.
            std::string token;
            int easiness = -1;
            if (!parseHashcash(r.headers, &token, &easiness)) {
                *netError = QObject::tr("MEGA asked for a check (HTTP 402) that CloudBerry could not read.");
                return QVariant();
            }
            megaLog(QString("402 check: level %1, token %2...").arg(easiness).arg(QString::fromLatin1(token.substr(0, 8).c_str())));
            ++hashcashRounds;
            lastEasiness = easiness;
            lastToken = token;
            g_hashcashLevel = easiness;
            g_hashcashRound = hashcashRounds;
            g_hashcashTriesRaw = 0;
            g_hashcashActive = 1;
            QTime hcClock;
            hcClock.start();
            const std::string nonce = megaHashcash(token, easiness, kHashcashSeconds, &g_hashcashTriesRaw);
            g_hashcashActive = 0;
            megaLog(QString("check %1 after %2 tries, %3 s%4").arg(nonce.empty() ? "NOT solved" : "solved")
                        .arg(g_hashcashTriesRaw).arg(hcClock.elapsed() / 1000)
                        .arg(nonce.empty() ? QString() : ", answer " + QString::fromLatin1(nonce.c_str())));
            if (nonce.empty()) {
                *netError = QObject::tr("MEGA's anti-abuse check (level %1) took longer than %2 minutes on the phone; try again later.")
                                .arg(easiness).arg(kHashcashSeconds / 60);
                return QVariant();
            }
            hashcashAnswer = "1:" + token + ":" + nonce;
            --attempt; // the proof of work round does not count as a retry
            continue;
        }
        if (!r.error.empty() || r.status != 200) {
            *netError = QString::fromUtf8(r.error.c_str());
            if (netError->isEmpty())
                *netError = QObject::tr("HTTP %1").arg(r.status);
            if (r.status == 500 || r.status == 503) {
                sleep(1 << attempt);
                continue;
            }
            return QVariant();
        }
        const QVariant answer = jda.loadFromBuffer(toQ(r.body));
        if (jda.hasError()) {
            *netError = QObject::tr("unreadable answer from MEGA");
            return QVariant();
        }
        QVariant first = answer.type() == QVariant::List ? answer.toList().value(0) : answer;
        bool isNum = false;
        const int code = first.toInt(&isNum);
        if (first.type() != QVariant::Map && first.type() != QVariant::List && isNum && code < 0) {
            megaLog(QString("<- %1 MEGA error %2").arg(cmd.value("a").toString()).arg(code));
            if (code == -3 || code == -4) { // EAGAIN / ERATELIMIT: back off and retry
                sleep(1 << attempt);
                continue;
            }
            *err = code;
            return QVariant();
        }
        return first;
    }
    *netError = QObject::tr("MEGA did not answer after several tries.");
    return QVariant();
}

QString megaLogin(const QString &email, const QString &password, MegaSession *session,
                  const QString &mfaCode, QByteArray *pwKeyCache, QByteArray *uhCache, int *apiError)
{
    const QString user = email.trimmed().toLower();
    int err = 0;
    QString net;
    std::string pwKey, uh;
    if (pwKeyCache && uhCache && pwKeyCache->size() == 16 && !uhCache->isEmpty()) {
        pwKey = toStd(*pwKeyCache);
        uh = toStd(*uhCache);
    } else {
        const std::string pw = toStd(password.toUtf8());
        QVariantMap pre;
        pre["a"] = "us0";
        pre["user"] = user;
        const QVariantMap pre0 = apiCall(pre, QString(), &err, &net).toMap();
        if (!net.isEmpty())
            return net;
        if (err)
            return megaErrorText(err);
        megaLog(QString("account version %1").arg(pre0.value("v").toInt()));
        if (pre0.value("v").toInt() == 2) {
            const std::string derived = megaDeriveV2(pw, b64urlDecode(toStd(pre0.value("s").toString().toLatin1())));
            if (derived.size() != 32)
                return QObject::tr("Could not derive the password key.");
            pwKey = derived.substr(0, 16);
            uh = b64urlEncode(derived.substr(16, 16));
        } else {
            pwKey = megaPrepareKeyV1(pw);
            uh = megaUserHashV1(toStd(user.toUtf8()), pwKey);
        }
    }
    QVariantMap us;
    us["a"] = "us";
    us["user"] = user;
    us["uh"] = QString::fromLatin1(uh.c_str());
    const QString code = mfaCode.trimmed().remove(' ');
    if (!code.isEmpty())
        us["mfa"] = code;
    const QVariantMap res = apiCall(us, QString(), &err, &net).toMap();
    if (!net.isEmpty())
        return net;
    if (err) {
        if (apiError)
            *apiError = err;
        if (err == -26 && pwKeyCache && uhCache) {
            *pwKeyCache = toQ(pwKey);
            *uhCache = toQ(uh);
            megaLog("two-factor code needed");
        }
        if (err == -26 && !code.isEmpty())
            return QObject::tr("The code was not accepted. Enter the current 6-digit code.");
        return megaErrorText(err);
    }
    const std::string master = aesEcbDecrypt(pwKey, b64urlDecode(toStd(res.value("k").toString().toLatin1())));
    if (master.size() != 16)
        return QObject::tr("Could not decrypt the master key.");
    if (!res.contains("csid"))
        return QObject::tr("MEGA sent no session (this login type is not supported yet).");
    const std::string privk = aesEcbDecrypt(master, b64urlDecode(toStd(res.value("privk").toString().toLatin1())));
    std::string sid;
    if (!megaDecryptSid(privk, toStd(res.value("csid").toString().toLatin1()), &sid))
        return QObject::tr("Could not decrypt the session (wrong password?).");
    session->sid = QString::fromLatin1(sid.c_str());
    session->masterKey = toQ(master);
    session->userHandle = res.value("u").toString();
    megaLog(QString("signed in"));
    return QString();
}

QString megaFetchNodes(const MegaSession &session, QList<MegaNode> *nodes)
{
    int err = 0;
    QString net;
    QVariantMap f;
    f["a"] = "f";
    f["c"] = 1;
    f["r"] = 1;
    const QVariantMap res = apiCall(f, session.sid, &err, &net).toMap();
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    const std::string master = toStd(session.masterKey);
    const QVariantList list = res.value("f").toList();
    nodes->clear();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        MegaNode n;
        n.handle = m.value("h").toString();
        n.parent = m.value("p").toString();
        n.type = m.value("t").toInt();
        n.size = m.value("s").toLongLong();
        n.timestamp = m.value("ts").toLongLong();
        if (n.type == 2) n.name = QObject::tr("Cloud Drive");
        if (n.type == 3) n.name = QObject::tr("Inbox");
        if (n.type == 4) n.name = QObject::tr("Rubbish bin");
        if (n.type == 0 || n.type == 1) {
            // "k" = "owner:key/owner2:key2"; use the key encrypted for this account.
            const QStringList keys = m.value("k").toString().split('/');
            for (int k = 0; k < keys.size(); ++k) {
                const int colon = keys.at(k).indexOf(':');
                if (colon < 0 || keys.at(k).left(colon) != session.userHandle)
                    continue;
                std::string aes, iv;
                const std::string enc = b64urlDecode(toStd(keys.at(k).mid(colon + 1).toLatin1()));
                if (megaNodeKey(enc, master, n.type == 0, &aes, &iv)) {
                    n.aesKey = toQ(aes);
                    n.iv = toQ(iv);
                    if (n.type == 0 && enc.size() == 32)
                        n.linkKey = toQ(aesEcbDecrypt(master, enc));
                }
                break;
            }
            if (!n.aesKey.isEmpty()) {
                const std::string json = megaDecryptAttr(toStd(m.value("a").toString().toLatin1()), toStd(n.aesKey));
                bb::data::JsonDataAccess jda;
                n.attrJson = toQ(json);
                n.name = jda.loadFromBuffer(n.attrJson).toMap().value("n").toString();
            }
            if (n.name.isEmpty())
                n.name = QObject::tr("(encrypted name)");
        }
        nodes->append(n);
    }
    megaLog(QString("loaded %1 items").arg(nodes->size()));
    return QString();
}

struct DownloadSink {
    QFile *file;
    MegaCtr *ctr;
    QAtomicInt *progress;
    QAtomicInt *cancel;
    qint64 done;
    bool writeError;
    QByteArray out;
};

static bool downloadSink(const char *data, size_t len, void *ctx)
{
    DownloadSink *s = static_cast<DownloadSink *>(ctx);
    if (*s->cancel != 0)
        return false;
    s->out.resize(int(len));
    s->ctr->process(data, len, s->out.data());
    if (s->file->write(s->out) != qint64(len)) {
        s->writeError = true;
        return false;
    }
    s->done += qint64(len);
    *s->progress = int(qMin<qint64>(s->done / 1024, 0x7fffffff)); // KiB
    return true;
}

// Asks MEGA where the encrypted content of a file is.
static QString downloadAddress(const MegaSession &session, const MegaNode &node,
                               std::string *host, std::string *reqPath, qint64 *size)
{
    if (node.aesKey.size() != 16 || node.iv.size() != 8)
        return QObject::tr("This file's key is not available.");
    int err = 0;
    QString net;
    QVariantMap g;
    g["a"] = "g";
    g["g"] = 1;
    g["n"] = node.handle;
    g["ssl"] = 2; // https download URL
    const QVariantMap res = apiCall(g, session.sid, &err, &net).toMap();
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    const QUrl url(res.value("g").toString());
    *size = res.value("s").toLongLong();
    if (url.scheme() != "https" || url.host().isEmpty())
        return QObject::tr("MEGA sent no download address.");
    QByteArray h = url.host().toUtf8();
    if (url.port() > 0)
        h += ':' + QByteArray::number(url.port());
    QByteArray p = url.encodedPath();
    if (p.isEmpty())
        p = "/";
    if (url.hasQuery())
        p += '?' + url.encodedQuery();
    *host = toStd(h);
    *reqPath = toStd(p);
    return QString();
}

struct DecryptSink {
    MegaCtr *ctr;
    TlsSink next;
    void *nextCtx;
    qint64 done;
    QByteArray out;
};

static bool decryptSink(const char *data, size_t len, void *ctx)
{
    DecryptSink *s = static_cast<DecryptSink *>(ctx);
    s->out.resize(int(len));
    s->ctr->process(data, len, s->out.data());
    s->done += qint64(len);
    return s->next(s->out.constData(), len, s->nextCtx);
}

QString megaStream(const MegaSession &session, const MegaNode &node, TlsSink sink, void *sinkCtx)
{
    std::string host, reqPath;
    qint64 size = 0;
    const QString error = downloadAddress(session, node, &host, &reqPath, &size);
    if (!error.isEmpty() || size == 0)
        return error;
    MegaCtr ctr(toStd(node.aesKey), toStd(node.iv));
    DecryptSink s;
    s.ctr = &ctr;
    s.next = sink;
    s.nextCtx = sinkCtx;
    s.done = 0;
    std::vector<std::string> headers;
    headers.push_back("User-Agent: CloudBerry/0.1 (BlackBerry 10)");
    const TlsHttpResult r = tlsHttpRequest("GET", host, std::string(), reqPath, headers, std::string(), kCaFile,
                                           std::string(), std::string(), std::string(), 60000, decryptSink, &s);
    if (!r.error.empty())
        return QString::fromUtf8(r.error.c_str());
    if (r.status != 200)
        return QObject::tr("Download failed (HTTP %1).").arg(r.status);
    if (s.done != size)
        return QObject::tr("Download incomplete (%1 of %2 bytes).").arg(s.done).arg(size);
    return QString();
}

QString megaDownload(const MegaSession &session, const MegaNode &node, const QString &path,
                     QAtomicInt *progress, QAtomicInt *cancel)
{
    std::string host, reqPath;
    qint64 size = 0;
    const QString addressError = downloadAddress(session, node, &host, &reqPath, &size);
    if (!addressError.isEmpty())
        return addressError;

    QFile file(path + ".part");
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QObject::tr("Cannot write %1: %2").arg(file.fileName(), file.errorString());
    MegaCtr ctr(toStd(node.aesKey), toStd(node.iv));
    DownloadSink sink;
    sink.file = &file;
    sink.ctr = &ctr;
    sink.progress = progress;
    sink.cancel = cancel;
    sink.done = 0;
    sink.writeError = false;
    std::vector<std::string> headers;
    headers.push_back("User-Agent: CloudBerry/0.1 (BlackBerry 10)");
    const TlsHttpResult r = tlsHttpRequest("GET", host, std::string(), reqPath, headers,
                                           std::string(), kCaFile, std::string(), std::string(),
                                           std::string(), 60000, downloadSink, &sink);
    file.close();
    QString error;
    if (*cancel != 0)
        error = QObject::tr("Download cancelled.");
    else if (sink.writeError)
        error = QObject::tr("Writing the file failed (storage full?).");
    else if (!r.error.empty())
        error = QString::fromUtf8(r.error.c_str());
    else if (r.status != 200)
        error = QObject::tr("Download failed (HTTP %1).").arg(r.status);
    else if (size > 0 && sink.done != size)
        error = QObject::tr("Download incomplete (%1 of %2 bytes).").arg(sink.done).arg(size);
    if (!error.isEmpty()) {
        QFile::remove(path + ".part");
        return error;
    }
    QFile::remove(path);
    if (!QFile::rename(path + ".part", path))
        return QObject::tr("Could not rename the downloaded file.");
    megaLog(QString("download finished, %1 bytes").arg(node.size));
    return QString();
}

// {"n":"<name>"} with JSON escaping (written by hand so the name stays exact).
static QByteArray nameAttrJson(const QString &name)
{
    QString esc;
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        if (c == '"' || c == '\\')
            esc += QString("\\") + c;
        else if (c.unicode() < 0x20)
            esc += QString("\\u%1").arg(c.unicode(), 4, 16, QChar('0'));
        else
            esc += c;
    }
    return ("{\"n\":\"" + esc + "\"}").toUtf8();
}

// Upload as MEGA's SDK / mega.py do: random 128-bit key + 64-bit nonce, AES-CTR
// encrypted chunks POSTed to <upload url>/<offset>, CBC-MAC per chunk, then
// command "p" creates the new file node. Never overwrites or deletes anything.
QString megaUpload(const MegaSession &session, const QString &localPath, const QString &targetHandle,
                   QAtomicInt *progress, QAtomicInt *cancel, QString *newHandle, const QString &replaces)
{
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly))
        return QObject::tr("Cannot read %1: %2").arg(localPath, file.errorString());
    const qint64 size = file.size();
    const std::string rnd = megaRandom(24);
    if (rnd.size() != 24)
        return QObject::tr("No random numbers available for the file key.");
    const std::string aesKey = rnd.substr(0, 16);
    const std::string nonce = rnd.substr(16, 8);

    int err = 0;
    QString net;
    QVariantMap u;
    u["a"] = "u";
    u["s"] = size;
    u["ssl"] = 2;
    const QVariantMap ures = apiCall(u, session.sid, &err, &net).toMap();
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    QUrl url(ures.value("p").toString());
    if (url.scheme() == "http")
        url.setScheme("https");
    if (url.scheme() != "https" || url.host().isEmpty())
        return QObject::tr("MEGA sent no upload address.");
    QByteArray host = url.host().toUtf8();
    if (url.port() > 0)
        host += ':' + QByteArray::number(url.port());
    const QByteArray basePath = url.encodedPath();
    megaLog(QString("upload started, %1 bytes").arg(size));

    MegaCtr ctr(aesKey, nonce);
    MegaMac mac(aesKey, nonce);
    std::string completion;
    qint64 pos = 0;
    do {
        if (*cancel != 0)
            return QObject::tr("Upload cancelled.");
        const qint64 end = size > 0 ? megaChunkEnd(pos, size) : 0;
        QByteArray plain = file.read(end - pos);
        if (plain.size() != end - pos)
            return QObject::tr("Reading the file failed.");
        mac.addChunk(plain.constData(), size_t(plain.size()));
        std::string enc(size_t(plain.size()), '\0');
        if (!plain.isEmpty())
            ctr.process(plain.constData(), size_t(plain.size()), &enc[0]);
        std::vector<std::string> headers;
        headers.push_back("User-Agent: CloudBerry/0.1 (BlackBerry 10)");
        headers.push_back("Content-Type: application/octet-stream");
        const QByteArray reqPath = basePath + "/" + QByteArray::number(pos);
        TlsHttpResult r;
        for (int attempt = 0; attempt < 4; ++attempt) {
            r = tlsHttpRequest("POST", toStd(host), std::string(), toStd(reqPath), headers, enc,
                               kCaFile, std::string(), std::string(), std::string(), 120000);
            if (r.error.empty() && r.status == 200)
                break;
            megaLog(QString("upload chunk at %1: %2").arg(pos)
                        .arg(r.error.empty() ? QString("HTTP %1").arg(r.status) : QString::fromUtf8(r.error.c_str())));
            sleep(1 << attempt);
        }
        if (!r.error.empty())
            return QString::fromUtf8(r.error.c_str());
        if (r.status != 200)
            return QObject::tr("Upload failed (HTTP %1).").arg(r.status);
        const QByteArray answer = toQ(r.body).trimmed();
        if (!answer.isEmpty()) {
            bool isNum = false;
            const int code = answer.toInt(&isNum);
            if (isNum && code < 0) {
                megaLog(QString("upload chunk at %1: MEGA error %2").arg(pos).arg(code));
                return megaErrorText(code);
            }
            completion = toStd(answer);
        }
        pos = end;
        *progress = int(pos / 1024);
    } while (pos < size);
    file.close();
    if (completion.empty())
        return QObject::tr("MEGA did not confirm the upload.");

    const std::string meta = mac.metaMac();
    std::string key32(32, '\0');
    const std::string tail = nonce + meta;
    for (int i = 0; i < 16; ++i)
        key32[i] = char(aesKey[i] ^ tail[i]);
    for (int i = 0; i < 16; ++i)
        key32[16 + i] = tail[i];
    const std::string encKey = aesEcbEncrypt(toStd(session.masterKey), key32);

    const QByteArray attrJson = nameAttrJson(QFileInfo(localPath).fileName());

    QVariantMap node;
    node["h"] = QString::fromLatin1(completion.c_str());
    node["t"] = 0;
    node["a"] = QString::fromLatin1(megaEncryptAttr(toStd(attrJson), aesKey).c_str());
    node["k"] = QString::fromLatin1(b64urlEncode(encKey).c_str());
    QVariantMap p;
    p["a"] = "p";
    p["t"] = targetHandle;
    if (!replaces.isEmpty()) {
        // New version of an existing file; vb:1 keeps the old one as a version.
        node["ov"] = replaces;
        p["vb"] = 1;
    }
    p["n"] = QVariantList() << node;
    const QVariantMap pres = apiCall(p, session.sid, &err, &net).toMap();
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    const QVariantList created = pres.value("f").toList();
    if (newHandle && !created.isEmpty())
        *newHandle = created.first().toMap().value("h").toString();
    megaLog(QString("upload finished, %1 bytes").arg(size));
    return QString();
}

QString megaMove(const MegaSession &session, const QString &handle, const QString &target)
{
    int err = 0;
    QString net;
    QVariantMap m;
    m["a"] = "m";
    m["n"] = handle;
    m["t"] = target;
    apiCall(m, session.sid, &err, &net);
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    megaLog(QString("moved an item (%1)").arg(target == handle ? "?" : "ok"));
    return QString();
}

QString megaExportLink(const MegaSession &session, const MegaNode &node, QString *link)
{
    if (node.type != 0 || node.linkKey.size() != 32)
        return QObject::tr("Links can be made for files only.");
    int err = 0;
    QString net;
    QVariantMap l;
    l["a"] = "l";
    l["n"] = node.handle;
    const QVariant res = apiCall(l, session.sid, &err, &net);
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    const QString ph = res.toString();
    if (ph.isEmpty())
        return QObject::tr("MEGA sent no link.");
    *link = QString("https://mega.nz/file/%1#%2").arg(ph, QString::fromLatin1(b64urlEncode(toStd(node.linkKey)).c_str()));
    megaLog("public link made");
    return QString();
}

QString megaRename(const MegaSession &session, const MegaNode &node, const QString &name)
{
    if (name.isEmpty())
        return QObject::tr("The new name could not be written.");
    const QString err = megaSetAttr(session, node, "n", name);
    if (err.isEmpty())
        megaLog("renamed an item");
    return err;
}

QString megaSetAttr(const MegaSession &session, const MegaNode &node, const QString &key, const QString &value)
{
    if (node.aesKey.size() != 16 || node.attrJson.isEmpty())
        return QObject::tr("This item's name cannot be read, so it cannot be changed.");
    bb::data::JsonDataAccess jda;
    QVariantMap attrs = jda.loadFromBuffer(node.attrJson).toMap();
    if (attrs.isEmpty() || (key == "n" && value.isEmpty()))
        return QObject::tr("This item's name cannot be read, so it cannot be changed.");
    if (value.isEmpty())
        attrs.remove(key);
    else
        attrs[key] = value;
    QByteArray json;
    jda.saveToBuffer(attrs, &json);
    // Raw line breaks can only be formatting here (inside strings they are escaped).
    json.replace('\n', QByteArray()).replace('\r', QByteArray());
    if (jda.hasError() || json.isEmpty())
        return QObject::tr("The new name could not be written.");
    QVariantMap a;
    a["a"] = "a";
    a["n"] = node.handle;
    a["at"] = QString::fromLatin1(megaEncryptAttr(toStd(json), toStd(node.aesKey)).c_str());
    int err = 0;
    QString net;
    apiCall(a, session.sid, &err, &net);
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    return QString();
}

QString megaRemoveLink(const MegaSession &session, const QString &handle)
{
    int err = 0;
    QString net;
    QVariantMap l;
    l["a"] = "l";
    l["n"] = handle;
    l["d"] = 1;
    apiCall(l, session.sid, &err, &net);
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    megaLog("public link removed");
    return QString();
}

QString megaCreateFolder(const MegaSession &session, const QString &parentHandle, const QString &name,
                         QString *newHandle)
{
    const std::string key = megaRandom(16);
    if (key.size() != 16)
        return QObject::tr("No random numbers available for the folder key.");
    QVariantMap node;
    node["h"] = "xxxxxxxx";
    node["t"] = 1;
    node["a"] = QString::fromLatin1(megaEncryptAttr(toStd(nameAttrJson(name)), key).c_str());
    node["k"] = QString::fromLatin1(b64urlEncode(aesEcbEncrypt(toStd(session.masterKey), key)).c_str());
    QVariantMap p;
    p["a"] = "p";
    p["t"] = parentHandle;
    p["n"] = QVariantList() << node;
    int err = 0;
    QString net;
    const QVariantMap res = apiCall(p, session.sid, &err, &net).toMap();
    if (!net.isEmpty())
        return net;
    if (err)
        return megaErrorText(err);
    const QVariantList created = res.value("f").toList();
    if (created.isEmpty())
        return QObject::tr("MEGA did not create the folder.");
    if (newHandle)
        *newHandle = created.first().toMap().value("h").toString();
    megaLog("folder created");
    return QString();
}
