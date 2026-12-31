// SPDX-License-Identifier: MIT
#include "DavServer.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QTime>
#include <QUrl>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static const int kMaxOpen = 12;           // connections at once
static const int kMaxHeader = 16 * 1024;
static const size_t kStack = 256 * 1024;  // for the TLS client under a download
static const qint64 kMaxLog = 64 * 1024;

// ---- Log ----

// On the heap without a destructor: the toolchain cannot register static destructors.
static QMutex *const g_logMx = new QMutex;

QString davLogFile()
{
    return QDir::homePath() + "/files-service.log";
}

void davLog(const QString &line)
{
    QMutexLocker lock(g_logMx);
    const QString name = davLogFile();
    if (QFile(name).size() > kMaxLog) {
        QFile::remove(name + ".old");
        QFile::rename(name, name + ".old");
    }
    QFile file(name);
    if (file.open(QIODevice::Append))
        file.write((QDateTime::currentDateTime().toString("MM-dd hh:mm:ss ") + line + "\n").toUtf8());
}

QString davLogText()
{
    QFile file(davLogFile());
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    if (file.size() > 8000)
        file.seek(file.size() - 8000);
    const QStringList lines = QString::fromUtf8(file.readAll()).split('\n', QString::SkipEmptyParts);
    QStringList out;
    for (int i = lines.size() - 1; i >= 0 && out.size() < 60; --i)
        out << lines.at(i);
    return out.join("\n");
}

// ---- Sockets ----

static void setTimeouts(int fd, int seconds)
{
    struct timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&tv), sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&tv), sizeof tv);
}

static bool sendAll(int fd, const char *data, size_t len)
{
    while (len > 0) {
        const ssize_t n = ::send(fd, data, len, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        data += n;
        len -= size_t(n);
    }
    return true;
}

static sockaddr_in loopback(int port)
{
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(uint16_t(port));
    return a;
}

// ---- HTTP ----

static const char *reason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 207: return "Multi-Status";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    default: return "Service Unavailable";
    }
}

static bool sendHead(int fd, int status, const QByteArray &headers, qint64 length)
{
    const QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + " " + reason(status) + "\r\n" + headers
        + "Content-Length: " + QByteArray::number(length) + "\r\nConnection: close\r\n\r\n";
    return sendAll(fd, head.constData(), size_t(head.size()));
}

static bool sendAnswer(int fd, int status, const QByteArray &headers = QByteArray(), const QByteArray &body = QByteArray())
{
    return sendHead(fd, status, headers, body.size()) && sendAll(fd, body.constData(), size_t(body.size()));
}

static QByteArray headerValue(const QList<QByteArray> &lines, const char *name)
{
    for (int i = 1; i < lines.size(); ++i) {
        const int colon = lines.at(i).indexOf(':');
        if (colon > 0 && qstricmp(lines.at(i).left(colon).constData(), name) == 0)
            return lines.at(i).mid(colon + 1).trimmed();
    }
    return QByteArray();
}

static QByteArray httpDate(const QDateTime &time)
{
    const QDateTime t = time.isValid() ? time : QDateTime(QDate(2000, 1, 1), QTime(0, 0), Qt::UTC);
    return QLocale::c().toString(t, "ddd, dd MMM yyyy hh:mm:ss").toLatin1() + " GMT";
}

static QByteArray quotedTag(const DavItem &item)
{
    return "\"" + QUrl::toPercentEncoding(item.tag) + "\"";
}

static QByteArray xmlText(const QString &s)
{
    QString out;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == '&')
            out += "&amp;";
        else if (c == '<')
            out += "&lt;";
        else if (c == '>')
            out += "&gt;";
        else if (c.unicode() < 0x20 || c.unicode() == 0xfffe || c.unicode() == 0xffff)
            out += '_'; // not allowed in XML
        else
            out += c;
    }
    return out.toUtf8();
}

// All programs of the app link this one object file, so they agree on it within a build.
static QByteArray sameBuild()
{
    return "SAME-" + QByteArray(__DATE__ "-" __TIME__).replace(' ', '-').replace(':', '-');
}

static QByteArray href(const QStringList &path, bool folder)
{
    QByteArray out;
    for (int i = 0; i < path.size(); ++i)
        out += "/" + QUrl::toPercentEncoding(path.at(i));
    return folder ? out + "/" : out;
}

// The same shape as the answers of Go's WebDAV server, which the File Manager's client is
// known to understand.
static QByteArray responseXml(const QStringList &path, const DavItem &item)
{
    QByteArray x = "<D:response><D:href>" + href(path, item.folder) + "</D:href><D:propstat><D:prop><D:displayname>"
        + xmlText(item.name) + "</D:displayname>";
    if (item.folder)
        x += "<D:resourcetype><D:collection xmlns:D=\"DAV:\"/></D:resourcetype>";
    else
        x += "<D:resourcetype></D:resourcetype><D:getcontentlength>" + QByteArray::number(qMax<qint64>(item.size, 0))
            + "</D:getcontentlength><D:getcontenttype>application/octet-stream</D:getcontenttype><D:getetag>"
            + quotedTag(item) + "</D:getetag>";
    return x + "<D:getlastmodified>" + httpDate(item.time)
        + "</D:getlastmodified></D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>";
}

// ---- The server ----

DavServer::DavServer(DavTree *tree, const QByteArray &secret)
    : m_tree(tree), m_auth("Basic " + ("u:" + secret).toBase64()), m_fd(-1), m_port(0)
{
}

DavServer::~DavServer()
{
    if (m_fd >= 0)
        ::close(m_fd);
}

QString DavServer::open(int port)
{
    m_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (m_fd < 0)
        return QString::fromLocal8Bit(strerror(errno));
    fcntl(m_fd, F_SETFD, FD_CLOEXEC);
    const int on = 1;
    setsockopt(m_fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&on), sizeof on);
    sockaddr_in a = loopback(port);
    socklen_t size = sizeof a;
    if (::bind(m_fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::listen(m_fd, 8) != 0
        || ::getsockname(m_fd, reinterpret_cast<sockaddr *>(&a), &size) != 0) {
        const QString error = QString::fromLocal8Bit(strerror(errno));
        ::close(m_fd);
        m_fd = -1;
        return error;
    }
    m_port = ntohs(a.sin_port);
    return QString();
}

struct Connection {
    DavServer *server;
    int fd;
};

static void *serve(void *arg)
{
    Connection *c = static_cast<Connection *>(arg);
    c->server->handle(c->fd);
    ::close(c->fd);
    c->server->release();
    delete c;
    return 0;
}

// Sleeps in accept(), so it costs nothing while the File Manager asks for nothing.
void DavServer::run()
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, kStack);
    while (int(m_quit) == 0) {
        const int fd = ::accept(m_fd, 0, 0);
        if (fd < 0) {
            if (errno != EINTR && errno != ECONNABORTED)
                usleep(200 * 1000); // out of descriptors, for example
            continue;
        }
        if (int(m_quit) != 0) {
            ::close(fd);
            break;
        }
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        setTimeouts(fd, 20);
        if (m_open.fetchAndAddOrdered(1) >= kMaxOpen) {
            release();
            sendAnswer(fd, 503);
            ::close(fd);
            continue;
        }
        Connection *c = new Connection;
        c->server = this;
        c->fd = fd;
        pthread_t thread;
        if (pthread_create(&thread, &attr, &serve, c) != 0) {
            ::close(fd);
            delete c;
            release();
        }
    }
    pthread_attr_destroy(&attr);
    for (int i = 0; i < 50 && int(m_open) > 0; ++i)
        usleep(100 * 1000);
}

void DavServer::quit()
{
    m_quit = 1;
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0); // wakes accept()
    if (fd < 0)
        return;
    const sockaddr_in a = loopback(m_port);
    ::connect(fd, reinterpret_cast<const sockaddr *>(&a), sizeof a);
    ::close(fd);
}

static bool readHeader(int fd, QByteArray *raw)
{
    char buf[2048];
    while (!raw->contains("\r\n\r\n")) {
        if (raw->size() > kMaxHeader)
            return false;
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        raw->append(buf, int(n));
    }
    return true;
}

// Reads what the client still sends (the body of a refused upload), at most a little:
// closing at once would reset the connection before it has seen the answer.
static void drain(int fd)
{
    ::shutdown(fd, SHUT_WR);
    setTimeouts(fd, 2);
    char buf[4096];
    for (int i = 0; i < 256; ++i)
        if (::recv(fd, buf, sizeof buf, 0) <= 0)
            break;
}

void DavServer::handle(int fd)
{
    QByteArray raw;
    if (!readHeader(fd, &raw))
        return;
    const QByteArray head = raw.left(raw.indexOf("\r\n\r\n")).replace("\r\n", "\n");
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> request = lines.at(0).split(' ');
    if (request.size() != 3 || !request.at(2).startsWith("HTTP/1.")) {
        sendAnswer(fd, 400);
        drain(fd);
        return;
    }
    const QByteArray method = request.at(0);
    QByteArray target = request.at(1);
    if (headerValue(lines, "Authorization") != m_auth) {
        // The File Manager's client looks for this header in exactly this spelling.
        sendAnswer(fd, 401, "WWW-Authenticate: Basic realm=\"CloudBerry\"\r\n");
        drain(fd);
        return;
    }
    if (target.startsWith("http://"))
        target = target.mid(qMax(7, target.indexOf('/', 7)));
    if (target.contains('?'))
        target = target.left(target.indexOf('?'));
    QStringList path;
    const QList<QByteArray> parts = target.split('/');
    for (int i = 0; i < parts.size(); ++i)
        if (!parts.at(i).isEmpty())
            path << QUrl::fromPercentEncoding(parts.at(i));

    if (method == "OPTIONS")
        sendAnswer(fd, 200, "Allow: OPTIONS, GET, HEAD, PROPFIND\r\nDAV: 1\r\nMS-Author-Via: DAV\r\n");
    else if (method == "PROPFIND")
        propfind(fd, path, headerValue(lines, "Depth") != "0");
    else if (method == "GET" || method == "HEAD")
        get(fd, path, method == "HEAD");
    else if (method.startsWith("SAME-"))
        sendAnswer(fd, method == sameBuild() ? 200 : 403);
    else if (method == "QUIT") {
        sendAnswer(fd, 200);
        quit();
    } else {
        davLog(QString::fromLatin1(method.left(12)) + ": refused, the drive is read-only");
        sendAnswer(fd, 403);
    }
    drain(fd);
}

void DavServer::propfind(int fd, const QStringList &path, bool children)
{
    QTime clock;
    clock.start();
    DavItem self;
    QList<DavItem> items;
    int status = m_tree->find(path, &self);
    if (status == 200 && children && self.folder)
        status = m_tree->list(path, &items);
    if (status != 200) {
        davLog(QString("list: HTTP %1, %2 ms").arg(status).arg(clock.elapsed()));
        sendAnswer(fd, status);
        return;
    }
    QByteArray xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><D:multistatus xmlns:D=\"DAV:\">" + responseXml(path, self);
    for (int i = 0; i < items.size(); ++i)
        xml += responseXml(path + QStringList(items.at(i).name), items.at(i));
    xml += "</D:multistatus>";
    if (children)
        davLog(QString("list: %1 items, %2 ms").arg(items.size()).arg(clock.elapsed()));
    sendAnswer(fd, 207, "Content-Type: text/xml; charset=utf-8\r\n", xml);
}

// Passes a file on while it arrives. The length was promised from the folder's list, which
// may be old, so the newest piece is always held back: if the length turns out wrong, the
// client gets too little and knows that the file is not whole.
struct SendSink {
    int fd;
    QByteArray head;
    qint64 size, done;
    QByteArray held;
    bool started, gone;
};

static bool startSending(SendSink *s)
{
    if (s->started)
        return true;
    // The wait for another download may have been long: is the client still there?
    char c;
    const ssize_t n = ::recv(s->fd, &c, 1, MSG_PEEK | MSG_DONTWAIT);
    s->started = !(n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
        && sendHead(s->fd, 200, s->head, s->size);
    s->gone = !s->started;
    return s->started;
}

static bool sendSink(const char *data, size_t len, void *ctx)
{
    SendSink *s = static_cast<SendSink *>(ctx);
    s->done += qint64(len);
    if (s->done > s->size || !startSending(s))
        return false;
    if (!sendAll(s->fd, s->held.constData(), size_t(s->held.size()))) {
        s->gone = true;
        return false;
    }
    s->held = QByteArray(data, int(len));
    return true;
}

void DavServer::get(int fd, const QStringList &path, bool head)
{
    DavItem item;
    const int status = m_tree->find(path, &item);
    if (status != 200 || item.folder) {
        sendAnswer(fd, status != 200 ? status : 405);
        return;
    }
    SendSink s;
    s.fd = fd;
    s.head = "Content-Type: application/octet-stream\r\nLast-Modified: " + httpDate(item.time) + "\r\nETag: " + quotedTag(item) + "\r\n";
    s.size = qMax<qint64>(item.size, 0);
    s.done = 0;
    s.started = s.gone = false;
    if (head) {
        sendHead(fd, 200, s.head, s.size);
        return;
    }
    QTime clock;
    clock.start();
    const bool whole = m_tree->send(path, sendSink, &s);
    const bool good = whole && s.done == s.size && startSending(&s) && sendAll(fd, s.held.constData(), size_t(s.held.size()));
    if (!good && !s.started && !s.gone)
        sendAnswer(fd, 503);
    davLog(QString("file: %1 of %2 KB, %3 ms%4").arg(s.done / 1024).arg(s.size / 1024).arg(clock.elapsed())
           .arg(QString::fromLatin1(good ? "" : s.gone ? ", the File Manager stopped" : ", FAILED")));
}

bool DavServer::ask(int port, const QByteArray &secret, const char *method)
{
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return false;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    setTimeouts(fd, 3);
    const sockaddr_in a = loopback(port);
    const QByteArray request = QByteArray(method) + " / HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Basic "
        + ("u:" + secret).toBase64() + "\r\n\r\n";
    char buf[13];
    bool ok = ::connect(fd, reinterpret_cast<const sockaddr *>(&a), sizeof a) == 0
        && sendAll(fd, request.constData(), size_t(request.size()));
    size_t have = 0;
    while (ok && have < 12) {
        const ssize_t n = ::recv(fd, buf + have, 12 - have, 0);
        ok = n > 0;
        have += ok ? size_t(n) : 0;
    }
    ::close(fd);
    return ok && memcmp(buf, "HTTP/1.1 200", 12) == 0;
}

bool DavServer::endOld(int port, const QByteArray &secret)
{
    // Asked twice: a busy service may answer late, and it must not be ended for that.
    for (int i = 0; i < 2; ++i)
        if (!ask(port, secret, "OPTIONS") || ask(port, secret, sameBuild().constData()))
            return false;
    if (!ask(port, secret, "QUIT"))
        return false;
    for (int i = 0; i < 20 && ask(port, secret, "OPTIONS"); ++i)
        usleep(250 * 1000);
    sleep(2); // the system must notice the end, or it hands the next start to the old process
    davLog("service of an older version ended");
    return true;
}
