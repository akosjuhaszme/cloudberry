// SPDX-License-Identifier: MIT
#ifndef ONLINEDRIVE_H
#define ONLINEDRIVE_H

#include <QFutureWatcher>
#include <QObject>
#include <QSettings>
#include <QStringList>

class BackgroundTimer;
namespace bb { namespace system { class InvokeManager; } }

// The switch for the whole content of all signed-in clouds in the File Manager, one entry each. The work is done by the service in files.cpp.
class OnlineDrive : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    explicit OnlineDrive(QObject *parent = 0);
    bool on() const { return m_on; }
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    Q_INVOKABLE void setOn(bool on);
    // The last lines of the service's log, newest first.
    Q_INVOKABLE QString logText() const;

signals:
    void changed();

public slots:
    void refresh();

private slots:
    void resume();
    void onDone();

private:
    enum Task { TurnOn, TurnOff, Resume };
    static QString work(int task, const QByteArray &secret);
    void start(Task task);
    void startService();

    QSettings m_settings;
    bb::system::InvokeManager *m_invoke;
    BackgroundTimer *m_timer;
    QFutureWatcher<QString> m_watcher;
    Task m_task;
    bool m_on, m_busy, m_replaced;
    QStringList m_accounts; // that the entries were made for
    QString m_status;
};

#endif
