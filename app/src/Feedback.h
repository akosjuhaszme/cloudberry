// SPDX-License-Identifier: MIT
// Feedback by e-mail: opens the phone's own mail composer with a prepared
// message. Nothing is sent until the user presses Send there.
// Shared between the Berry apps: only the repository and the address differ.
#pragma once
#include <QObject>
#include <QString>

namespace bb { namespace system { class InvokeManager; } }

class Feedback : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString address READ address CONSTANT)
    Q_PROPERTY(QString formUrl READ formUrl CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString system READ systemText CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    // address may be empty: the composer then opens without a recipient.
    // titles: the log has names of notes or lists after a colon, see LogScrub.h.
    Feedback(const QString &address, const QString &formUrl, bool titles = false, QObject *parent = 0);

    QString address() const { return m_address; }
    QString formUrl() const { return m_formUrl; }
    QString error() const { return m_error; }
    QString version() const;
    QString systemText() const; // app version, phone model, OS version

    // kind: "bug report", "idea" or "question". title and text may be empty.
    // log: newest line first; empty = the user did not ask for it. Private things in it are hidden.
    Q_INVOKABLE void write(const QString &kind, const QString &title, const QString &text, const QString &log);

signals:
    void errorChanged();

private slots:
    void onFinished();

private:
    void setError(const QString &text);

    QString m_address;
    QString m_formUrl;
    QString m_error;
    bool m_titles;
    bb::system::InvokeManager *m_invoke;
};
