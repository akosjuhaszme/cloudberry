// SPDX-License-Identifier: MIT
// The page that takes the Dropbox code over the Wi-Fi.
#include "CodePage.h"
#include "check.h"
#include <psa/crypto.h>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTcpSocket>
#include <QTimer>

class Codes : public QObject
{
    Q_OBJECT
public:
    QStringList got;
public Q_SLOTS:
    void add(const QString &code) { got << code; }
};

static QByteArray ask(int port, const QList<QByteArray> &parts)
{
    QTcpSocket s;
    QEventLoop loop;
    QObject::connect(&s, SIGNAL(disconnected()), &loop, SLOT(quit()));
    QTimer::singleShot(5000, &loop, SLOT(quit()));
    s.connectToHost("127.0.0.1", quint16(port));
    s.waitForConnected(2000);
    for (int i = 0; i < parts.size(); ++i) {
        s.write(parts.at(i));
        s.flush();
        QEventLoop pause;
        QTimer::singleShot(30, &pause, SLOT(quit()));
        pause.exec();
    }
    if (s.state() != QAbstractSocket::UnconnectedState)
        loop.exec();
    return s.readAll();
}

static QByteArray form(const QByteArray &path, const QByteArray &body)
{
    return "POST " + path + " HTTP/1.1\r\nHost: x\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    CHECK(psa_crypto_init() == PSA_SUCCESS);
    const QString code = "aB3-_" + QString(38, 'x');
    CHECK(CodePage::cleanCode(" " + code.left(20) + "\n" + code.mid(20) + " ") == code);
    CHECK(CodePage::cleanCode("hello").isEmpty() && CodePage::cleanCode(code + "<").isEmpty());

    CodePage page;
    Codes codes;
    QObject::connect(&page, SIGNAL(codeArrived(QString)), &codes, SLOT(add(QString)));
    CHECK(page.open("127.0.0.1", "https://www.dropbox.com/oauth2/authorize?a=1&b=2"));
    const int port = page.serverPort();
    const QByteArray path = page.path().toLatin1();
    CHECK(path.size() == 17);
    const QByteArray shown = ask(port, QList<QByteArray>() << "GET " + path + " HTTP/1.1\r\n" << "Host: x\r\n\r\n");
    CHECK(shown.startsWith("HTTP/1.1 200") && shown.contains("authorize?a=1&amp;b=2\""));
    CHECK(ask(port, QList<QByteArray>() << "GET / HTTP/1.1\r\n\r\n").startsWith("HTTP/1.1 404"));
    CHECK(ask(port, QList<QByteArray>() << form("/wrong", "code=" + code.toLatin1())).startsWith("HTTP/1.1 404"));
    CHECK(ask(port, QList<QByteArray>() << form(path, "code=no")).contains("not a code"));
    CHECK(ask(port, QList<QByteArray>() << QByteArray(20000, 'x')).startsWith("HTTP/1.1 404"));
    CHECK(codes.got.isEmpty());
    const QByteArray sent = form(path, "code=+" + code.toLatin1() + "%0D%0A");
    CHECK(ask(port, QList<QByteArray>() << sent.left(90) << sent.mid(90)).contains("Sent"));
    CHECK(codes.got == QStringList(code));
    return result("code page");
}

#include "test_codepage.moc"
