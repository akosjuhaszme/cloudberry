// SPDX-License-Identifier: MIT
#include "BackupFormat.h"

QString xmlAttribute(const QString &text)
{
    QString out;
    out.reserve(text.size() + 16);
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        const ushort u = c.unicode();
        if (c.isHighSurrogate()) {
            // Emoji: only complete pairs are valid.
            if (i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
                out += c;
                out += text.at(++i);
            }
            continue;
        }
        if (c.isLowSurrogate() || u == 0xFFFE || u == 0xFFFF)
            continue;
        switch (u) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\n': out += "&#10;"; break;
        case '\r': out += "&#13;"; break;
        case '\t': out += "&#9;"; break;
        default:
            if (u >= 0x20)
                out += c;
        }
    }
    return out;
}

static QByteArray millis(const QDateTime &t)
{
    return QByteArray::number(t.toMSecsSinceEpoch());
}

QByteArray smsXmlHead(int count, const QDateTime &made)
{
    return "<?xml version='1.0' encoding='UTF-8' standalone='yes' ?>\n<smses count=\""
        + QByteArray::number(count) + "\" backup_date=\"" + millis(made) + "\" type=\"full\">\n";
}

QByteArray smsXmlLine(const QString &address, const QString &name, const QDateTime &when,
                      bool received, const QString &text)
{
    QByteArray line = "  <sms protocol=\"0\" address=\"";
    line += xmlAttribute(address).toUtf8();
    line += "\" date=\"" + millis(when);
    line += received ? "\" type=\"1\"" : "\" type=\"2\"";
    line += " subject=\"null\" body=\"" + xmlAttribute(text).toUtf8();
    line += "\" toa=\"null\" sc_toa=\"null\" service_center=\"null\" read=\"1\" status=\"-1\" locked=\"0\" readable_date=\"";
    line += when.toString("yyyy-MM-dd hh:mm:ss").toUtf8();
    line += "\" contact_name=\"" + xmlAttribute(name.isEmpty() ? QString::fromLatin1("(Unknown)") : name).toUtf8();
    line += "\" />\n";
    return line;
}

QByteArray smsXmlTail()
{
    return "</smses>\n";
}

QByteArray tidyVCard(const QByteArray &card)
{
    const QByteArray c = card.trimmed();
    if (!c.toUpper().startsWith("BEGIN:VCARD") || !c.toUpper().endsWith("END:VCARD"))
        return QByteArray();
    return c + "\r\n";
}

QString backupFileName(const QString &what, const QString &suffix, const QDateTime &made)
{
    return what + made.toString("-yyyyMMdd-hhmmss.") + suffix;
}
