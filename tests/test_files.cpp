// SPDX-License-Identifier: MIT
// The File Manager service: the WebDAV server is asked over real sockets, the clouds
// behind it are fake.
#include "CloudTree.h"
#include "FileSource.h"
#include "check.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QMap>
#include <QStringList>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

static QMutex mx;
static QMap<QString, int> asked; // folder id -> how often it was listed

static QByteArray big()
{
    QByteArray b;
    for (int i = 0; i < 300000; ++i)
        b += char(i * 7 % 251);
    return b;
}

struct FakeService : public CloudService {
    QVariantMap m_state;
    static CloudEntry item(const char *id, const char *name, bool folder, qint64 size = -1)
    {
        CloudEntry e;
        e.id = id;
        e.name = QString::fromUtf8(name);
        e.folder = folder;
        e.size = size;
        e.time = QDateTime(QDate(2026, 12, 24), QTime(18, 5, 0), Qt::UTC);
        return e;
    }
    virtual QString list(const CloudEntry &folder, QList<CloudEntry> *out)
    {
        QMutexLocker lock(&mx);
        ++asked[folder.id];
        if (folder.id == "broken")
            return "No connection.";
        if (folder.id == "sub") {
            *out << item("big", "big.bin", false, 300000) << item("old", "grown.txt", false, 5) << item("short", "cut.txt", false, 9000)
                 << item("pack", "Book.pages", false, 50) << item("zero", "zero", false, 0) << item("off", "fails.txt", false, 5);
        } else if (folder.id.isEmpty()) {
            CloudEntry paper = item("p", "Paper", false);
            paper.canDownload = false;
            *out << item("sub", "K\xC3\xA9pek & <1>%20#?", true) << item("a", "x/y.txt", false, 4) << item("b", "x_y.txt", false, 5)
                 << item("broken", "broken", true) << paper;
        }
        return QString();
    }
    virtual QString stream(const CloudEntry &f, TlsSink sink, void *ctx, StreamInfo *info)
    {
        QByteArray data = f.id == "big" ? big() : f.id == "a" ? QByteArray("four") : f.id == "b" ? QByteArray("five!")
            : f.id == "old" ? QByteArray("longer now") : f.id == "short" ? QByteArray(5000, 'x') : QByteArray("archive");
        info->package = f.id == "pack";
        if (f.id == "off")
            return "HTTP 500";
        if (f.id == "zero")
            return QString();
        for (int i = 0; i < data.size(); i += 4096)
            if (!sink(data.constData() + i, size_t(qMin(4096, data.size() - i)), ctx))
                return "cancelled";
        m_state.insert("token", 2);
        return QString();
    }
    virtual QString download(const CloudEntry &, QString *, QAtomicInt *, QAtomicInt *) { return "no"; }
    virtual QVariantMap state() const { return m_state; }
};

struct FakeAccounts : public CloudAccounts {
    QString stamps[Count];
    virtual QString name(int a) const { return a == 0 ? "MEGA" : a == 1 ? "Dropbox" : "iCloud Drive"; }
    virtual QString stamp(int a) { QMutexLocker lock(&mx); return stamps[a]; }
    virtual CloudService *open(int, const QVariantMap *state)
    {
        FakeService *s = new FakeService;
        s->m_state = state ? *state : QVariantMap();
        if (!state)
            s->m_state.insert("token", 1);
        return s;
    }
};

static int port = 0;
static const char *const kAuth = "Authorization: Basic dTpzZWNyZXQ=\r\n"; // u:secret

struct Answer {
    int status;
    QByteArray head, body;
};

static Answer ask(const QByteArray &method, const QByteArray &path, const QByteArray &headers = QByteArray(), const char *auth = kAuth)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(uint16_t(port));
    CHECK(connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0);
    const QByteArray request = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" + auth + headers + "\r\n";
    CHECK(send(fd, request.constData(), size_t(request.size()), 0) == request.size());
    QByteArray raw;
    char buf[5000];
    ssize_t n;
    while ((n = recv(fd, buf, sizeof buf, 0)) > 0)
        raw.append(buf, int(n));
    close(fd);
    Answer r;
    const int end = raw.indexOf("\r\n\r\n");
    r.head = raw.left(end);
    r.body = raw.mid(end + 4);
    r.status = r.head.mid(9, 3).toInt();
    return r;
}

static QStringList names(const Answer &a, QStringList *hrefs = 0)
{
    QDomDocument doc;
    CHECK(doc.setContent(a.body, true));
    QStringList out;
    const QDomNodeList list = doc.documentElement().childNodes();
    for (int i = 0; i < list.size(); ++i) {
        const QDomElement e = list.at(i).toElement();
        out << e.elementsByTagName("displayname").at(0).toElement().text();
        if (hrefs)
            *hrefs << e.elementsByTagName("href").at(0).toElement().text();
    }
    return out;
}

static bool whole(const Answer &a)
{
    return a.head.contains("Content-Length: " + QByteArray::number(a.body.size()) + "\r\n");
}

static void *runServer(void *s)
{
    static_cast<DavServer *>(s)->run();
    return 0;
}

static void *parallel(void *)
{
    for (int i = 0; i < 10; ++i) {
        CHECK(ask("GET", "/MEGA/K%C3%A9pek%20%26%20%3C1%3E%2520%23%3F/big.bin").body == big());
        CHECK(ask("PROPFIND", "/Dropbox/", "Depth: 1\r\n").status == 207);
    }
    return 0;
}

static void testServer()
{
    FakeAccounts accounts;
    accounts.stamps[0] = "1";
    accounts.stamps[1] = "1";
    CloudTree tree(&accounts);
    DavServer server(&tree, "secret");
    CHECK(server.open(0).isEmpty());
    port = server.port();
    pthread_t thread;
    pthread_create(&thread, 0, &runServer, &server);

    Answer a = ask("OPTIONS", "/", "", "");
    CHECK(a.status == 401 && a.head.contains("WWW-Authenticate: Basic "));
    CHECK(ask("GET", "/MEGA/x_y.txt", "", "Authorization: Basic dTp3cm9uZw==\r\n").status == 401);
    a = ask("OPTIONS", "/");
    CHECK(a.status == 200 && a.head.contains("DAV: 1") && whole(a));

    a = ask("PROPFIND", "/", "Depth: 1\r\n");
    CHECK(a.status == 207 && whole(a) && names(a) == (QStringList() << "" << "MEGA" << "Dropbox")); // iCloud: signed out
    CHECK(asked.isEmpty()); // nothing was asked on the internet for that
    CHECK(ask("PROPFIND", "/iCloud%20Drive/", "Depth: 1\r\n").status == 404);

    QStringList hrefs;
    a = ask("PROPFIND", "/MEGA", "Depth: 1\r\n");
    const QString sub = QString::fromUtf8("K\xC3\xA9pek & <1>%20#?");
    CHECK(names(a, &hrefs) == (QStringList() << "MEGA" << sub << "x_y.txt" << "x_y (2).txt" << "broken"));
    CHECK(hrefs.at(0) == "/MEGA/" && hrefs.at(1) == "/MEGA/K%C3%A9pek%20%26%20%3C1%3E%2520%23%3F/" && hrefs.at(3) == "/MEGA/x_y%20%282%29.txt");
    CHECK(a.body.contains("Thu, 24 Dec 2026 18:05:00 GMT") && a.body.contains("<D:getcontentlength>4<"));
    const QByteArray dir = hrefs.at(1).toLatin1();
    a = ask("PROPFIND", dir, "Depth: 0\r\n");
    CHECK(names(a) == QStringList(sub) && asked.value("sub") == 0); // its content was not needed
    a = ask("PROPFIND", dir, "Depth: 1\r\n");
    CHECK(names(a).size() == 7 && asked.value("sub") == 1 && asked.value("") == 1);
    CHECK(ask("PROPFIND", "http://127.0.0.1" + dir + "big.bin", "Depth: 0\r\n").status == 207);
    CHECK(ask("PROPFIND", "/MEGA/broken", "Depth: 1\r\n").status == 503);
    CHECK(ask("PROPFIND", "/MEGA/nothing", "Depth: 0\r\n").status == 404);
    CHECK(ask("PROPFIND", "/MEGA/../etc", "Depth: 0\r\n").status == 404);

    CHECK(ask("GET", "/MEGA/x_y.txt").body == "four" && ask("GET", "/MEGA/x_y%20(2).txt").body == "five!");
    a = ask("GET", dir + "big.bin");
    CHECK(a.status == 200 && whole(a) && a.body == big());
    a = ask("HEAD", dir + "big.bin");
    CHECK(a.status == 200 && a.head.contains("Content-Length: 300000\r\n") && a.body.isEmpty());
    a = ask("GET", dir + "zero");
    CHECK(a.status == 200 && whole(a) && a.body.isEmpty());
    // Never a wrong file that looks whole.
    a = ask("GET", dir + "grown.txt");
    CHECK(a.status == 503);
    CHECK(asked.value("sub") == 1);
    a = ask("GET", dir + "cut.txt");
    CHECK(asked.value("sub") == 2); // the length did not fit, so the folder is listed again
    CHECK(a.status == 200 && !whole(a) && a.head.contains("Content-Length: 9000\r\n") && a.body.size() < 5000);
    CHECK(ask("GET", dir + "Book.pages").status == 503);
    CHECK(ask("GET", dir + "fails.txt").status == 503);
    CHECK(ask("GET", dir).status == 405);

    const char *const changing[] = { "PUT", "DELETE", "MKCOL", "MOVE", "PROPPATCH", "POST" };
    for (size_t i = 0; i < sizeof changing / sizeof changing[0]; ++i)
        CHECK(ask(changing[i], dir + "big.bin", "Content-Length: 0\r\n").status == 403);
    CHECK(ask("GET", "nonsense HTTP/1.1 x").status == 400);

    pthread_t threads[4];
    for (int i = 0; i < 4; ++i)
        pthread_create(&threads[i], 0, &parallel, 0);
    for (int i = 0; i < 4; ++i)
        pthread_join(threads[i], 0);

    { QMutexLocker lock(&mx); accounts.stamps[0] = ""; } // signed out in the app
    sleep(2);
    CHECK(names(ask("PROPFIND", "/", "Depth: 1\r\n")) == (QStringList() << "" << "Dropbox"));
    CHECK(ask("GET", "/MEGA/x_y.txt").status == 404);

    CHECK(!DavServer::ask(port, "wrong", "QUIT") && DavServer::ask(port, "secret", "OPTIONS"));
    CHECK(!DavServer::endOld(port, "secret") && !DavServer::ask(port, "secret", "SAME-other"));
    CHECK(DavServer::ask(port, "secret", "QUIT"));
    pthread_join(thread, 0);
}

static void testServers()
{
    QStringList items;
    CHECK(jsonArrayItems("[]", &items) && items.isEmpty());
    CHECK(jsonArrayItems(" [{\"a\":\"],\\\"{\"}, {\"b\":[1,2]}] ", &items) && items.size() == 2 && items.at(1) == "{\"b\":[1,2]}");
    items.clear();
    CHECK(!jsonArrayItems("[{]", &items) && !jsonArrayItems("{}", &items) && !jsonArrayItems("[\"a]", &items));

    const QByteArray secret(32, 'a');
    const QString old = "{\"server_name\":\"CloudBerry-Online\",\"server_addr\":\"http://127.0.0.1\",\"username\":\"u\",\"password\":\"x\",\"port\":47821}";
    QString both;
    const QStringList names = QStringList() << "Dropbox" << "MEGA";
    for (int i = 0; i < names.size(); ++i)
        both += QString(i ? "," : "") + "{\"server_name\":\"" + names.at(i) + "\",\"server_addr\":\"http://127.0.0.1/" + names.at(i)
            + "\",\"username\":\"u\",\"password\":\"" + QString(secret) + "\",\"port\":47821}";
    const QString link = "{\"server_name\":\"Link \\\\ PC\", \"port\":1}";
    CHECK(filesServersLine("@status\n", secret, names) == "servers:json:[" + both + "]");
    CHECK(filesServersLine("@status\nservers:json:[" + link + "]\nx::y\n", secret, names) == "servers:json:[" + link + "," + both + "]");
    CHECK(filesServersLine("servers:json:[" + old + "," + link + "]", secret, names) == "servers:json:[" + link + "," + both + "]");
    CHECK(filesServersLine("servers:json:[" + link + "," + both + "]", secret, QStringList()) == "servers:json:[" + link + "]");
    CHECK(filesServersLine("servers:json:[nonsense]", secret, names).isEmpty() && filesServersLine("servers:json:{}", secret, names).isEmpty());
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    signal(SIGPIPE, SIG_IGN);
    testServers();
    testServer();
    return result("files");
}
