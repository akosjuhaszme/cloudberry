// SPDX-License-Identifier: MIT
#include "CodePage.h"
#include "AppleCrypto.h"

#include <QtNetwork/QHostAddress>
#include <QRegExp>
#include <QtNetwork/QTcpSocket>
#include <QTimer>
#include <QUrl>
#ifdef __QNX__
#include <bps/netstatus.h>
#endif

static const int kMaxRequest = 16 * 1024;
static const int kMaxOpen = 8;

CodePage::CodePage(QObject *parent)
    : QTcpServer(parent)
{
    connect(this, SIGNAL(newConnection()), this, SLOT(onConnection()));
}

bool CodePage::open(const QString &address, const QString &authUrl)
{
    close();
    const std::string random = randomBytes(8);
    if (random.empty())
        return false;
    m_token = QString::fromLatin1(QByteArray(random.data(), int(random.size())).toHex());
    m_authUrl = authUrl;
    return listen(QHostAddress(address), 0);
}

QString CodePage::cleanCode(const QString &text)
{
    QString code = text;
    code.remove(QRegExp("\\s"));
    return QRegExp("[A-Za-z0-9_-]{20,200}").exactMatch(code) ? code : QString();
}

QString CodePage::wifiAddress()
{
    QString found;
#ifdef __QNX__
    netstatus_interface_list_t list;
    if (netstatus_get_interfaces(&list) != BPS_SUCCESS)
        return found;
    for (int i = 0; i < list.num_interfaces && found.isEmpty(); ++i) {
        netstatus_interface_details_t *details = 0;
        if (netstatus_get_interface_details(list.interfaces[i], &details) != BPS_SUCCESS)
            continue;
        if (netstatus_interface_get_type(details) == NETSTATUS_INTERFACE_TYPE_WIFI && netstatus_interface_is_connected(details)) {
            for (int j = 0; j < netstatus_interface_get_num_ip_addresses(details) && found.isEmpty(); ++j) {
                const QHostAddress a(QString::fromLatin1(netstatus_interface_get_ip_address(details, j)));
                if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.toString().startsWith("169.254."))
                    found = a.toString();
            }
        }
        netstatus_free_interface_details(&details);
    }
    netstatus_free_interfaces(&list);
#endif
    return found;
}

void CodePage::onConnection()
{
    while (QTcpSocket *socket = nextPendingConnection()) {
        connect(socket, SIGNAL(disconnected()), socket, SLOT(deleteLater()));
        if (findChildren<QTcpSocket *>().size() > kMaxOpen) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        connect(socket, SIGNAL(readyRead()), this, SLOT(onData()));
        QTimer::singleShot(30000, socket, SLOT(deleteLater())); // nobody keeps a connection open
    }
}

static QByteArray page(const QByteArray &content)
{
    return "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\">"
           "<meta name=\"referrer\" content=\"no-referrer\"><title>CloudBerry</title><style>"
           "body{font:18px sans-serif;max-width:32em;margin:1.5em auto;padding:0 1em}"
           "a.b,button{display:block;box-sizing:border-box;width:100%;padding:.8em;border:0;border-radius:.4em;background:#0061fe;"
           "color:#fff;font:inherit;text-align:center;text-decoration:none}"
           "textarea{box-sizing:border-box;width:100%;font:inherit;margin-bottom:.6em}</style></head><body>" + content + "</body></html>";
}

void CodePage::onData()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket || socket->property("done").toBool())
        return;
    const QByteArray data = socket->peek(kMaxRequest + 1);
    const int end = data.indexOf("\r\n\r\n");
    int length = 0;
    if (end >= 0) {
        const QList<QByteArray> lines = data.left(end).split('\n');
        for (int i = 1; i < lines.size(); ++i)
            if (lines.at(i).toLower().startsWith("content-length:"))
                length = qBound(0, lines.at(i).mid(15).trimmed().toInt(), kMaxRequest);
    }
    const bool tooLong = data.size() > kMaxRequest || end + 4 + length > kMaxRequest;
    if (!tooLong && (end < 0 || data.size() < end + 4 + length))
        return; // more to come

    const QList<QByteArray> first = data.left(data.indexOf('\r')).split(' ');
    QByteArray status = "200 OK", body;
    QString code;
    if (tooLong || first.size() < 2 || first.at(1) != path().toLatin1()) {
        status = "404 Not Found";
        body = page("<p>This page is over. Start the sign-in on the BlackBerry again and scan the new code.</p>");
    } else {
        QByteArray note;
        if (first.at(0) == "POST") {
            const QByteArray form = data.mid(end + 4, length);
            if (form.startsWith("code="))
                code = cleanCode(QUrl::fromPercentEncoding(form.mid(5).split('&').first().replace('+', ' ')));
            if (code.isEmpty())
                note = "<p><b>That is not a code from Dropbox. Copy all of it.</b></p>";
        }
        QByteArray link = m_authUrl.toLatin1();
        link.replace('&', "&amp;").replace('"', "&quot;").replace('<', "&lt;");
        body = code.isEmpty()
            ? page("<h2>CloudBerry: sign in to Dropbox</h2>" + note +
                   "<p>1. Allow CloudBerry at Dropbox and copy the code it shows.</p>"
                   "<p><a class=\"b\" href=\"" + link + "\" target=\"_blank\" rel=\"noopener noreferrer\">Open Dropbox</a></p>"
                   "<p>2. Come back to this page and paste the code.</p>"
                   "<form method=\"post\"><textarea name=\"code\" rows=\"3\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\"></textarea>"
                   "<button>Send to the BlackBerry</button></form>")
            : page("<h2>Sent</h2><p>The BlackBerry finishes the sign-in. You can close this page.</p>");
    }
    socket->setProperty("done", true);
    socket->write("HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n"
                  "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->read(kMaxRequest + 1);
    socket->disconnectFromHost();
    if (!code.isEmpty())
        emit codeArrived(code);
}
