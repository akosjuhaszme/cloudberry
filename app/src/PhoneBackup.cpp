// SPDX-License-Identifier: MIT
#include "PhoneBackup.h"
#include "BackupFormat.h"
#include "LocalFiles.h"
#include "MegaApi.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

#include <bb/pim/account/AccountService>
#include <bb/pim/account/Provider>
#include <bb/pim/account/Service>
#include <bb/pim/contacts/ContactListFilters>
#include <bb/pim/contacts/ContactService>
#include <bb/pim/message/Attachment>
#include <bb/pim/message/Message>
#include <bb/pim/message/MessageBody>
#include <bb/pim/message/MessageContact>
#include <bb/pim/message/MessageFilter>
#include <bb/pim/message/MessageService>

using namespace bb::pim::account;
using namespace bb::pim::contacts;
using namespace bb::pim::message;

static const char *const kBackupDir = "/accounts/1000/shared/documents/CloudBerry backup";
static const int kPage = 100;
static const int kBudgetMs = 60; // work per step, so the page stays usable

PhoneBackup::PhoneBackup(QObject *parent)
    : QObject(parent)
    , m_stage(Idle)
    , m_wantMessages(false)
    , m_writeFailed(false)
    , m_contacts(0)
    , m_next(0)
    , m_written(0)
    , m_skipped(0)
    , m_messages(0)
    , m_account(0)
    , m_media(0)
    , m_missing(0)
{
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(step()));
}

PhoneBackup::~PhoneBackup()
{
    if (m_file.isOpen()) {
        m_file.close();
        m_file.remove();
    }
    if (m_body.isOpen()) {
        m_body.close();
        m_body.remove();
    }
    delete m_contacts;
    delete m_messages;
}

void PhoneBackup::setStatus(const QString &s)
{
    m_status = s;
    emit changed();
}

bool PhoneBackup::openFile(const QString &path)
{
    m_finalPath = path;
    m_writeFailed = false;
    m_file.setFileName(path + ".part");
    return m_file.open(QIODevice::WriteOnly | QIODevice::Truncate);
}

bool PhoneBackup::put(const QByteArray &data)
{
    if (m_file.write(data) != data.size())
        m_writeFailed = true;
    return !m_writeFailed;
}

bool PhoneBackup::finishFile()
{
    const bool ok = !m_writeFailed && m_file.flush();
    m_file.close();
    if (!ok || !m_file.rename(m_finalPath)) {
        m_file.remove();
        return false;
    }
    m_files << m_finalPath;
    return true;
}

void PhoneBackup::fail(const QString &why)
{
    m_timer.stop();
    m_stage = Idle;
    if (m_file.isOpen()) {
        m_file.close();
        m_file.remove();
    }
    if (m_body.isOpen()) {
        m_body.close();
        m_body.remove();
    }
    m_ids.clear();
    m_seen.clear();
    m_conversations.clear();
    m_report << why;
    megaLog("phone backup: " + why);
    setStatus(m_report.join("\n"));
}

void PhoneBackup::cancel()
{
    if (running())
        fail(tr("Stopped. The unfinished file was removed."));
}

void PhoneBackup::start(bool contacts, bool messages)
{
    if (running() || (!contacts && !messages))
        return;
    m_files.clear();
    m_report.clear();
    m_made = QDateTime::currentDateTime();
    m_wantMessages = messages;
    if (!QDir().mkpath(QString::fromLatin1(kBackupDir))) {
        fail(tr("Could not make the folder in Documents. Has CloudBerry the Shared files permission?"));
        return;
    }
    if (!contacts) {
        beginMessages();
        return;
    }
    if (!m_contacts)
        m_contacts = new ContactService();
    m_ids.clear();
    m_seen.clear();
    m_next = m_written = m_skipped = 0;
    if (!openFile(QString::fromLatin1(kBackupDir) + "/" + backupFileName("contacts", "vcf", m_made))) {
        fail(tr("Could not write into Documents."));
        return;
    }
    m_stage = ContactPages;
    setStatus(tr("Reading the contacts…"));
    m_timer.start(0);
}

void PhoneBackup::step()
{
    QElapsedTimer spent;
    spent.start();
    const Stage stage = m_stage;
    do {
        switch (m_stage) {
        case ContactPages: contactPage(); break;
        case ContactCards: contactCard(); break;
        case MessageList: messageList(); break;
        case Messages: conversation(); break;
        case Idle: return;
        }
    } while (m_stage == stage && spent.elapsed() < kBudgetMs);
    if (m_stage == ContactCards)
        setStatus(tr("Contacts: %1 of %2").arg(m_next).arg(m_ids.size()));
    else if (m_stage == Messages)
        setStatus(tr("Text messages: conversation %1 of %2").arg(m_next).arg(m_conversations.size()));
}

void PhoneBackup::contactPage()
{
    ContactListFilters filters;
    filters.setLimit(kPage);
    if (!m_ids.isEmpty())
        filters.setAnchorId(m_ids.last());
    const QList<Contact> page = m_contacts->contacts(filters);
    int added = 0;
    for (int i = 0; i < page.size(); ++i) {
        const ContactId id = page.at(i).id();
        if (m_seen.contains(id))
            continue;
        m_seen.insert(id);
        m_ids << id;
        ++added;
    }
    // Nothing new also ends it, so a page that repeats itself cannot loop forever.
    if (added > 0)
        return;
    if (m_ids.isEmpty()) {
        m_file.close();
        m_file.remove();
        m_report << tr("Contacts: none found. If the phone has contacts, allow Contacts for CloudBerry in Settings > Security and Privacy > Application Permissions.");
        megaLog("phone backup: no contacts returned");
        if (m_wantMessages)
            beginMessages();
        else
            finish();
        return;
    }
    m_stage = ContactCards;
}

void PhoneBackup::contactCard()
{
    if (m_next < m_ids.size()) {
        const QByteArray card = tidyVCard(m_contacts->contactToVCard(m_ids.at(m_next++)));
        if (card.isEmpty())
            ++m_skipped;
        else if (put(card))
            ++m_written;
        else
            fail(tr("Could not write the contacts file. Is the storage full?"));
        return;
    }
    if (!finishFile()) {
        fail(tr("Could not write the contacts file. Is the storage full?"));
        return;
    }
    QString line = tr("Contacts: %1 saved").arg(m_written);
    if (m_skipped > 0)
        line += tr(", %1 could not be read").arg(m_skipped);
    m_report << line + ".";
    megaLog(QString("phone backup: contacts %1 saved, %2 unreadable").arg(m_written).arg(m_skipped));
    m_ids.clear();
    m_seen.clear();
    if (m_wantMessages)
        beginMessages();
    else
        finish();
}

void PhoneBackup::beginMessages()
{
    m_next = m_written = m_skipped = m_media = m_missing = 0;
    m_stage = MessageList;
    setStatus(tr("Reading the text messages…"));
    m_timer.start(0);
}

void PhoneBackup::messageList()
{
    AccountService accounts;
    const QList<Account> all = accounts.accounts(Service::Messages);
    bool found = false;
    for (int i = 0; i < all.size() && !found; ++i) {
        if (all.at(i).provider().id() == "sms-mms") {
            m_account = all.at(i).id();
            found = true;
        }
    }
    if (found) {
        if (!m_messages)
            m_messages = new MessageService();
        m_conversations = m_messages->conversations(m_account, MessageFilter());
    }
    if (m_conversations.isEmpty()) {
        m_report << tr("Text messages: none found. If the phone has messages, allow Text Messages for CloudBerry in Settings > Security and Privacy > Application Permissions.");
        megaLog(QString("phone backup: no conversations (accounts %1, SMS account %2)").arg(all.size()).arg(found ? "found" : "missing"));
        finish();
        return;
    }
    m_body.setFileName(QDir::homePath() + "/sms-backup.tmp");
    if (!openFile(QString::fromLatin1(kBackupDir) + "/" + backupFileName("sms", "xml", m_made))
            || !m_body.open(QIODevice::ReadWrite | QIODevice::Truncate)) {
        fail(tr("Could not write the messages file."));
        return;
    }
    m_stage = Messages;
}

// The text of a message. The phone keeps an SMS as a text/plain part.
static QString messageText(const Message &m, int *media)
{
    QString text = m.body(MessageBody::PlainText).plainText();
    const bool fromBody = !text.isEmpty();
    for (int i = 0; i < m.attachmentCount(); ++i) {
        const Attachment part = m.attachmentAt(i);
        const QString type = part.mimeType().toLower();
        if (type.startsWith("text/plain")) {
            if (!fromBody)
                text += QString::fromUtf8(part.data());
        } else if (type != "application/smil") {
            ++*media;
        }
    }
    return text;
}

void PhoneBackup::conversation()
{
    if (m_next < m_conversations.size()) {
        const Conversation talk = m_conversations.at(m_next++);
        const QList<MessageContact> people = talk.participants();
        const QList<Message> list = m_messages->messagesInConversation(m_account, talk.id(), MessageFilter());
        if (list.size() < talk.messageCount())
            m_missing += talk.messageCount() - list.size();
        for (int i = 0; i < list.size(); ++i) {
            const Message m = list.at(i);
            if (!m.isValid() || m.isDraft())
                continue;
            const QString text = messageText(m, &m_media);
            if (text.isEmpty()) {
                ++m_skipped;
                continue;
            }
            // A message sent to several people becomes one line for each of them.
            QList<MessageContact> other = people;
            if (m.isInbound() && !m.sender().address().isEmpty())
                other = QList<MessageContact>() << m.sender();
            if (other.isEmpty()) {
                ++m_skipped;
                continue;
            }
            for (int k = 0; k < other.size(); ++k) {
                const QByteArray line = smsXmlLine(other.at(k).address(), other.at(k).displayableName(),
                                                   m.deviceTimestamp(), m.isInbound(), text);
                if (m_body.write(line) != line.size()) {
                    fail(tr("Could not write the messages file. Is the storage full?"));
                    return;
                }
                ++m_written;
            }
        }
        return;
    }
    bool ok = m_body.flush() && m_body.seek(0) && put(smsXmlHead(m_written, m_made));
    while (ok && !m_body.atEnd()) {
        const QByteArray part = m_body.read(64 * 1024);
        ok = !part.isEmpty() && put(part);
    }
    ok = ok && put(smsXmlTail());
    m_body.close();
    m_body.remove();
    m_conversations.clear();
    if (!ok)
        m_writeFailed = true;
    if (!finishFile()) {
        fail(tr("Could not write the messages file. Is the storage full?"));
        return;
    }
    QString line = tr("Text messages: %1 saved").arg(m_written);
    if (m_skipped > 0)
        line += tr(", %1 without text left out").arg(m_skipped);
    if (m_media > 0)
        line += tr(", %1 pictures or other attachments not saved").arg(m_media);
    if (m_missing > 0)
        line += tr(", %1 not handed over by the phone").arg(m_missing);
    m_report << line + ".";
    megaLog(QString("phone backup: messages %1 saved, %2 without text, %3 attachments, %4 missing")
            .arg(m_written).arg(m_skipped).arg(m_media).arg(m_missing));
    finish();
}

void PhoneBackup::finish()
{
    m_timer.stop();
    m_stage = Idle;
    qint64 bytes = 0;
    for (int i = 0; i < m_files.size(); ++i)
        bytes += QFileInfo(m_files.at(i).toString()).size();
    if (!m_files.isEmpty())
        m_report << tr("In Documents, folder \"CloudBerry backup\" (%1).").arg(sizeText(bytes));
    setStatus(m_report.join("\n"));
}
