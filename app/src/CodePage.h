// SPDX-License-Identifier: MIT
#ifndef CODEPAGE_H
#define CODEPAGE_H

#include <QtNetwork/QTcpServer>

// While a Dropbox sign-in waits for its code, the phone serves one small web page to the
// same Wi-Fi: it leads to Dropbox, and the long code can be pasted into it instead of
// being typed on the phone. The page has a random address. The code alone is worth nothing
// to a listener: Dropbox also wants the verifier (PKCE), which never leaves the phone
// except to Dropbox.
class CodePage : public QTcpServer
{
    Q_OBJECT
public:
    explicit CodePage(QObject *parent = 0);
    // Serves on this address of the phone only. False if there is no port or random number.
    bool open(const QString &address, const QString &authUrl);
    QString path() const { return "/" + m_token; }

    // The letters a Dropbox code can have, without spaces and line ends; "" if it is none.
    static QString cleanCode(const QString &text);
    // The phone's own address on the Wi-Fi, "" without one.
    static QString wifiAddress();

Q_SIGNALS:
    void codeArrived(const QString &code);

private Q_SLOTS:
    void onConnection();
    void onData();

private:
    QString m_token, m_authUrl;
};

#endif
