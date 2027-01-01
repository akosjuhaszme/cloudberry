// SPDX-License-Identifier: MIT
#include "Feedback.h"
#include "LogScrub.h"

#include <QCoreApplication>
#include <QUrl>
#include <bb/device/HardwareInfo>
#include <bb/platform/PlatformInfo>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>

namespace {
// The whole message travels inside one mailto: address, so the log is cut.
const int kLogChars = 4000;
}

Feedback::Feedback(const QString &address, const QString &formUrl, bool titles, QObject *parent)
    : QObject(parent), m_address(address), m_formUrl(formUrl), m_titles(titles), m_invoke(new bb::system::InvokeManager(this))
{
}

QString Feedback::version() const
{
    return QCoreApplication::applicationVersion();
}

QString Feedback::systemText() const
{
    const bb::device::HardwareInfo hardware;
    const bb::platform::PlatformInfo platform;
    return QString("%1 %2, %3 (%4), OS %5")
        .arg(QCoreApplication::applicationName(), version(),
             hardware.modelName(), hardware.modelNumber(), platform.osVersion());
}

void Feedback::write(const QString &kind, const QString &title, const QString &text, const QString &log)
{
    setError(QString());
    QString body = text.trimmed();
    if (body.isEmpty())
        body = tr("What happened, or what would you like?") + "\n\n\n"
            + tr("What did you do just before, and what did you expect?");
    body += "\n\n\n--\n" + systemText() + "\n";
    if (!log.isEmpty()) {
        const QByteArray raw = log.toUtf8();
        const std::string clean = scrubLog(std::string(raw.constData(), size_t(raw.size())), m_titles);
        QString part = QString::fromUtf8(clean.data(), int(clean.size()));
        if (part.size() > kLogChars) {
            part.truncate(kLogChars);
            part.truncate(part.lastIndexOf('\n') + 1); // whole lines only
        }
        body += "\n" + tr("Log, newest line first. Delete anything you do not want to send:") + "\n" + part;
    }
    QString subject = QCoreApplication::applicationName() + " " + version() + ", " + kind;
    if (!title.trimmed().isEmpty())
        subject += ": " + title.trimmed();
    const QByteArray uri = "mailto:" + QUrl::toPercentEncoding(m_address, "@+")
        + "?subject=" + QUrl::toPercentEncoding(subject)
        + "&body=" + QUrl::toPercentEncoding(body.replace("\n", "\r\n"));

    bb::system::InvokeRequest request;
    request.setTarget("sys.pim.uib.email.hybridcomposer");
    request.setAction("bb.action.SENDEMAIL");
    request.setUri(QUrl::fromEncoded(uri));
    bb::system::InvokeTargetReply *reply = m_invoke->invoke(request);
    if (!reply) {
        setError(tr("The e-mail composer did not open."));
        return;
    }
    connect(reply, SIGNAL(finished()), this, SLOT(onFinished()));
}

void Feedback::onFinished()
{
    bb::system::InvokeTargetReply *reply = qobject_cast<bb::system::InvokeTargetReply *>(sender());
    if (!reply)
        return;
    reply->deleteLater();
    if (reply->error() != bb::system::InvokeReplyError::None)
        setError(tr("The e-mail composer did not open (error %1). Use the code below instead.").arg(int(reply->error())));
}

void Feedback::setError(const QString &text)
{
    if (text == m_error)
        return;
    m_error = text;
    emit errorChanged();
}
