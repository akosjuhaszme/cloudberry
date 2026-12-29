// SPDX-License-Identifier: MIT
// The backup files must be readable by strict parsers whatever the messages contain.
#include "BackupFormat.h"
#include "check.h"

#include <QXmlStreamReader>

int main()
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(1798650000123LL);
    QString nasty = QString::fromUtf8("Szia \"Ő\" & <b>'x'</b>\nmásodik\tsor \xF0\x9F\x98\x80");
    const QString clean = nasty;
    nasty.insert(4, QChar(0x01));      // not allowed in XML
    nasty.append(QChar(0xD83D));       // half an emoji
    QByteArray xml = smsXmlHead(2, t);
    xml += smsXmlLine("+36301234567", QString::fromUtf8("Kovács & Fia"), t, true, nasty);
    xml += smsXmlLine("+36301234567", QString(), t, false, "ok");
    xml += smsXmlTail();

    QXmlStreamReader in(xml);
    int n = 0;
    while (!in.atEnd()) {
        if (in.readNext() != QXmlStreamReader::StartElement)
            continue;
        const QXmlStreamAttributes a = in.attributes();
        if (in.name() == QLatin1String("smses")) {
            CHECK(a.value("count") == QLatin1String("2"));
        } else if (n++ == 0) {
            CHECK(a.value("body").toString() == clean);
            CHECK(a.value("contact_name").toString() == QString::fromUtf8("Kovács & Fia"));
            CHECK(a.value("date") == QLatin1String("1798650000123"));
            CHECK(a.value("type") == QLatin1String("1"));
        } else {
            CHECK(a.value("type") == QLatin1String("2"));
            CHECK(a.value("contact_name") == QLatin1String("(Unknown)"));
        }
    }
    CHECK(!in.hasError());
    CHECK(n == 2);

    CHECK(tidyVCard("BEGIN:VCARD\r\nFN:A\r\nEND:VCARD\r\n\r\n") == "BEGIN:VCARD\r\nFN:A\r\nEND:VCARD\r\n");
    CHECK(tidyVCard("BEGIN:VCARD\r\nFN:A").isEmpty());
    CHECK(tidyVCard("").isEmpty());
    CHECK(backupFileName("sms", "xml", QDateTime(QDate(2026, 12, 30), QTime(15, 30, 5))) == "sms-20261230-153005.xml");
    return result("backup");
}
