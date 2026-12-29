// SPDX-License-Identifier: MIT
#ifndef BACKUPFORMAT_H
#define BACKUPFORMAT_H

#include <QByteArray>
#include <QDateTime>
#include <QString>

// One text message as a line of the XML file that the Android app "SMS Backup &
// Restore" reads, so the messages can be moved to another phone. UTF-8.
QByteArray smsXmlHead(int count, const QDateTime &made);
QByteArray smsXmlLine(const QString &address, const QString &name, const QDateTime &when,
                      bool received, const QString &text);
QByteArray smsXmlTail();

// Text safe inside a double-quoted XML attribute; characters XML does not allow are left out.
QString xmlAttribute(const QString &text);

// A vCard from the phone, ending in exactly one line break; empty if it is not a vCard.
QByteArray tidyVCard(const QByteArray &card);

// "contacts-20261230-153000.vcf"
QString backupFileName(const QString &what, const QString &suffix, const QDateTime &made);

#endif
