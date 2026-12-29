// SPDX-License-Identifier: MIT
#include "BackgroundTimer.h"
#include "MegaApi.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTimer>
#include <bb/system/InvokeDateTime>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRecurrenceRule>
#include <bb/system/InvokeRecurrenceRuleFrequency>
#include <bb/system/InvokeReply>
#include <bb/system/InvokeReplyError>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>
#include <bb/system/InvokeTimerRequest>

using namespace bb::system;

static const char *kTimerId = "com.github.akosjuhaszme.cloudberry.timer";
static const char *kTarget = "com.github.akosjuhaszme.cloudberry.headless"; // see bar-descriptor.xml

BackgroundTimer::BackgroundTimer(QObject *parent)
    : QObject(parent), m_id(kTimerId), m_target(kTarget), m_key("background/timerFor")
    , m_invoke(new InvokeManager(this)), m_running(false), m_minutes(0), m_attempt(0), m_again(false)
{
}

BackgroundTimer::BackgroundTimer(const QString &id, const QString &target, const QString &settingsKey, QObject *parent)
    : QObject(parent), m_id(id), m_target(target), m_key(settingsKey)
    , m_invoke(new InvokeManager(this)), m_running(false), m_minutes(0), m_attempt(0), m_again(false)
{
}

void BackgroundTimer::ensure(int minutes)
{
    m_settings.sync();
    const QString want = QString("%1/%2").arg(QCoreApplication::applicationVersion()).arg(minutes);
    if (m_settings.value(m_key).toString() == want)
        return;
    apply(minutes);
}

void BackgroundTimer::apply(int minutes)
{
    m_minutes = minutes;
    if (m_running) {
        m_again = true;
        return;
    }
    m_running = true;
    m_again = false;
    m_attempt = 0;
    InvokeReply *reply = m_invoke->deregisterTimer(m_id);
    if (reply)
        connect(reply, SIGNAL(finished()), this, SLOT(onDeregistered()));
    else
        registerTimer();
}

void BackgroundTimer::onDeregistered()
{
    InvokeReply *reply = static_cast<InvokeReply *>(sender());
    reply->deleteLater();
    // A timer with the same id is refused, so let the old one go first.
    QTimer::singleShot(1000, this, SLOT(registerTimer()));
}

// Tries the wanted interval counted from midnight first, then without a start time.
// Never more often than chosen: every start wakes the phone and costs battery.
void BackgroundTimer::registerTimer()
{
    if (m_minutes <= 0) {
        m_running = false;
        m_settings.setValue(m_key, QString("%1/0").arg(QCoreApplication::applicationVersion()));
        megaLog("background: timer off");
        emit message(tr("Background sync is off."));
        if (m_again)
            apply(m_minutes);
        return;
    }
    InvokeRecurrenceRule rule(InvokeRecurrenceRuleFrequency::Minutely);
    if (m_attempt == 0)
        rule.setStartTime(InvokeDateTime(QDate::currentDate(), QTime(0, 0)));
    rule.setInterval(m_minutes);
    InvokeReply *reply = m_invoke->registerTimer(
        InvokeTimerRequest(m_id, rule, m_target));
    if (reply) {
        connect(reply, SIGNAL(finished()), this, SLOT(onRegistered()));
    } else {
        m_running = false;
        emit message(tr("Could not send the background timer to the system."));
    }
}

void BackgroundTimer::onRegistered()
{
    InvokeReply *reply = static_cast<InvokeReply *>(sender());
    reply->deleteLater();
    const int error = int(reply->error());
    if (error != int(InvokeReplyError::None) && ++m_attempt < 2 && !m_again) {
        QTimer::singleShot(1000, this, SLOT(registerTimer()));
        return;
    }
    m_running = false;
    if (m_again) {
        apply(m_minutes);
        return;
    }
    if (error != int(InvokeReplyError::None)) {
        megaLog(QString("background: timer refused (error %1)").arg(error));
        emit message(tr("The system refused the background timer (error %1).").arg(error));
        return;
    }
    m_settings.setValue(m_key, QString("%1/%2").arg(QCoreApplication::applicationVersion()).arg(m_minutes));
    m_settings.sync();
    megaLog(QString("background: timer every %1 min (attempt %2)").arg(m_minutes).arg(m_attempt + 1));
    emit message(tr("Background sync every %1 minutes, also when the app is closed.").arg(m_minutes));
}

void BackgroundTimer::tryNow()
{
    InvokeRequest request;
    request.setTarget(m_target);
    request.setAction("bb.action.system.TIMER_FIRED");
    request.setMimeType("application/vnd.blackberry.system.event.TIMER_FIRED");
    InvokeTargetReply *reply = m_invoke->invoke(request);
    if (reply)
        connect(reply, SIGNAL(finished()), this, SLOT(onTried()));
    else
        emit message(tr("Could not start the background program."));
}

void BackgroundTimer::onTried()
{
    InvokeTargetReply *reply = static_cast<InvokeTargetReply *>(sender());
    reply->deleteLater();
    emit message(reply->error() == InvokeReplyError::None
                     ? tr("Background program started; its result appears here in about a minute.")
                     : tr("The system did not start the background program (error %1).").arg(int(reply->error())));
}
