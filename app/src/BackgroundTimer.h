// SPDX-License-Identifier: MIT
#ifndef BACKGROUNDTIMER_H
#define BACKGROUNDTIMER_H

#include <QObject>
#include <QSettings>
#include <QString>

namespace bb { namespace system { class InvokeManager; } }

// Asks the system to start the background program (headless.cpp) every
// `minutes`, also while the app is closed. Same method as SyncBerry 0.4.1,
// which works on the Passport. Only works while the app is in the foreground.
class BackgroundTimer : public QObject
{
    Q_OBJECT
public:
    explicit BackgroundTimer(QObject *parent = 0);
    // Another timer for another background program; settingsKey remembers what was registered.
    BackgroundTimer(const QString &id, const QString &target, const QString &settingsKey, QObject *parent);
    // Registers (minutes > 0) or removes (0) the timer.
    void apply(int minutes);
    // Registers again only if it was not done for this version/interval.
    void ensure(int minutes);
    // Starts the background program now (a test that does not wait for the timer).
    void tryNow();

signals:
    void message(const QString &line);

private slots:
    void onDeregistered();
    void registerTimer();
    void onRegistered();
    void onTried();

private:
    QString m_id, m_target, m_key;
    bb::system::InvokeManager *m_invoke;
    QSettings m_settings;
    bool m_running;
    int m_minutes;
    int m_attempt;
    bool m_again;
};

#endif
