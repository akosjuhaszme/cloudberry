// SPDX-License-Identifier: MIT
#ifndef PHONEBACKUP_H
#define PHONEBACKUP_H

#include <QFile>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <bb/pim/account/Account>
#include <bb/pim/contacts/Contact>
#include <bb/pim/message/Conversation>

namespace bb { namespace pim {
namespace contacts { class ContactService; }
namespace message { class MessageService; }
} }

// Writes the phone's contacts (one vCard file) and text messages (one XML file, see
// BackupFormat.h) into Documents/CloudBerry backup. Only reads from the phone's own
// data. Works in small steps on the UI thread, where the PIM services live.
class PhoneBackup : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    // Finished files of the last run, for MegaClient::uploadBackup().
    Q_PROPERTY(QVariantList files READ files NOTIFY changed)

public:
    explicit PhoneBackup(QObject *parent = 0);
    ~PhoneBackup();

    bool running() const { return m_stage != Idle; }
    QString status() const { return m_status; }
    QVariantList files() const { return m_files; }

    Q_INVOKABLE void start(bool contacts, bool messages);
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void step();

private:
    enum Stage { Idle, ContactPages, ContactCards, MessageList, Messages };
    void setStatus(const QString &s);
    bool openFile(const QString &path);
    bool put(const QByteArray &data);
    bool finishFile();        // checks the writes, then gives the file its final name
    void fail(const QString &why);
    void beginMessages();
    void contactPage();
    void contactCard();
    void messageList();
    void conversation();
    void finish();

    Stage m_stage;
    QTimer m_timer;
    QString m_status;
    QVariantList m_files;
    QStringList m_report;
    QDateTime m_made;
    bool m_wantMessages;
    QFile m_file;
    QString m_finalPath;
    bool m_writeFailed;

    bb::pim::contacts::ContactService *m_contacts;
    QList<bb::pim::contacts::ContactId> m_ids;
    QSet<bb::pim::contacts::ContactId> m_seen;
    int m_next, m_written, m_skipped;

    bb::pim::message::MessageService *m_messages;
    bb::pim::account::AccountKey m_account;
    QList<bb::pim::message::Conversation> m_conversations;
    QFile m_body;             // message lines; the count belongs before them
    int m_media, m_missing;
};

#endif
