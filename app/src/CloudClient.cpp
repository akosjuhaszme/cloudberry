// SPDX-License-Identifier: MIT
#include "CloudClient.h"
#include "CloudStore.h"
#include "CodePage.h"
#include "DropboxApi.h"
#include "IcloudDrive.h"
#include "LocalFiles.h"
#include "MegaApi.h"
#include "qrcodegen.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtGui/QImage>
#include <QRegExp>
#include <QUrl>
#include <QVector>
#include <QtCore/QtConcurrentRun>
#include <bb/cascades/Application>
#include <bb/cascades/Invocation>
#include <bb/cascades/InvokeQuery>
#include <bb/system/Clipboard>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>


// Set by CI from a secret; without it the app asks for a key.
#ifndef DROPBOX_APP_KEY
#define DROPBOX_APP_KEY ""
#endif

// ---- Worker threads ----

CloudService *CloudClient::create(Service s, CloudHttp *http, const QVariantMap &state)
{
    if (s == Icloud)
        return new IcloudDrive(http, state);
    return new DropboxApi(http, state);
}

void CloudClient::runJob(Job *job)
{
    RealHttp http;
    if (job->task == List) {
        CloudService *service = create(job->service, &http, job->before);
        job->error = service->list(job->folder, &job->entries);
        job->signInAgain = service->signInAgain();
        job->state = service->state();
        delete service;
    } else if (job->task == SignOut) {
        if (job->service == Dropbox)
            job->error = DropboxApi(&http, job->before).signOut();
    } else if (job->task == DropboxCode) {
        DropboxApi api(&http, QVariantMap());
        job->error = api.signIn(job->key, job->code, job->verifier);
        job->signInAgain = api.signInAgain();
        job->state = api.state();
    } else {
        AppleSession apple(&http, job->before);
        job->outcome = job->task == AppleSignIn ? apple.signIn(job->account, job->password)
                     : job->task == AppleSms ? apple.sendSms()
                     : job->task == AppleNewCode ? apple.newCode() : apple.submitCode(job->code, job->password);
        job->error = apple.error();
        megaLog("icloud: " + apple.trace().join(", "));
        job->state = apple.state();
    }
    job->password.fill('x');
}

void CloudClient::runDownload(Download *job)
{
    RealHttp http;
    CloudService *service = create(job->service, &http, job->before);
    job->error = service->download(job->file, &job->path, &job->progress, &job->cancel);
    job->signInAgain = service->signInAgain();
    job->state = service->state();
    delete service;
}

// ---- The page ----

CloudClient::CloudClient(QObject *parent)
    : QObject(parent), m_current(Dropbox), m_job(0), m_download(0), m_total(0), m_done(0), m_failed(0),
      m_codePage(new CodePage(this)), m_authLocal(false), m_inBrowser(false),
      m_invoke(new bb::system::InvokeManager(this))
{
    connect(&m_jobWatcher, SIGNAL(finished()), this, SLOT(onJobDone()));
    connect(&m_downloadWatcher, SIGNAL(finished()), this, SLOT(onDownloadDone()));
    connect(&m_progressTimer, SIGNAL(timeout()), this, SLOT(onProgressTick()));
    m_progressTimer.setInterval(500);
    connect(m_codePage, SIGNAL(codeArrived(QString)), this, SLOT(onCodeArrived(QString)));
    connect(bb::cascades::Application::instance(), SIGNAL(fullscreen()), this, SLOT(onForeground()));
    for (int i = 0; i < Services; ++i) {
        m_sides[i].state = cloudLoadState(serviceId(Service(i)));
        m_sides[i].signedIn = m_settings.value(serviceId(Service(i)) + "/on").toBool() && !m_sides[i].state.isEmpty();
        m_sides[i].path << Folder();
    }
    // The app may have been closed while the code was fetched on another device.
    const QString url = m_settings.value("dropbox/url").toString();
    if (!url.isEmpty())
        showAuth(url);
}

QString CloudClient::folderTitle() const
{
    return side().path.size() > 1 ? side().path.last().self.name : serviceName();
}

QVariantList CloudClient::items() const
{
    QVariantList out;
    if (!signedIn())
        return out;
    const QList<CloudEntry> &entries = side().path.last().entries;
    for (int i = 0; i < entries.size(); ++i) {
        const CloudEntry &e = entries.at(i);
        QStringList text;
        if (e.folder)
            text << tr("Folder");
        else if (!e.canDownload)
            text << tr("Online document, cannot be downloaded");
        else if (e.size >= 0)
            text << sizeText(e.size);
        if (e.time.isValid())
            text << e.time.toLocalTime().toString("yyyy-MM-dd hh:mm");
        QVariantMap item;
        item["index"] = i;
        item["title"] = e.name;
        item["folder"] = e.folder;
        item["description"] = text.join(" · ");
        out << item;
    }
    return out;
}

void CloudClient::say(Service s, const QString &text)
{
    if (!text.isEmpty() && text != m_sides[s].status)
        megaLog(serviceId(s) + ": " + text);
    m_sides[s].status = text;
}

void CloudClient::show(const QString &service)
{
    m_current = service == "icloud" ? Icloud : Dropbox;
    emit changed();
    emit itemsChanged();
    load(false);
}

CloudClient::Job *CloudClient::newJob(Task task)
{
    if (m_job)
        return 0;
    Job *job = new Job;
    job->service = m_current;
    job->task = task;
    job->session = side().session;
    job->before = side().state;
    return job;
}

void CloudClient::start(Job *job)
{
    m_job = job;
    m_jobWatcher.setFuture(QtConcurrent::run(&CloudClient::runJob, job));
    emit changed();
}

// Loads the open folder. A folder seen before stays as it was until "Refresh".
void CloudClient::load(bool again)
{
    if (!signedIn() || (side().path.last().loaded && !again))
        return;
    Job *job = newJob(List);
    if (!job)
        return; // onJobDone() comes back here
    job->folder = side().path.last().self;
    say(m_current, m_download ? tr("Loading… (after the running download)") : tr("Loading…"));
    start(job);
}

void CloudClient::refresh()
{
    load(true);
}

void CloudClient::openFolder(int index)
{
    const QList<CloudEntry> &entries = side().path.last().entries;
    if (m_job || !signedIn() || index < 0 || index >= entries.size() || !entries.at(index).folder)
        return;
    Folder folder;
    folder.self = entries.at(index);
    side().path << folder;
    say(m_current, QString());
    emit itemsChanged();
    load(false);
    emit changed();
}

void CloudClient::goUp()
{
    if (!canGoUp())
        return;
    side().path.removeLast();
    say(m_current, QString());
    emit itemsChanged();
    emit changed();
    load(false);
}

static bool nameBefore(const CloudEntry &a, const CloudEntry &b)
{
    if (a.folder != b.folder)
        return a.folder;
    return QString::localeAwareCompare(a.name, b.name) < 0;
}

// A job may have renewed the session; keep that, unless the user signed out meanwhile.
void CloudClient::adopt(Service s, int session, const QVariantMap &before, const QVariantMap &state)
{
    if (session != m_sides[s].session || state.isEmpty() || state == before)
        return;
    m_sides[s].state = state;
    if (!cloudSaveState(serviceId(s), state))
        megaLog(serviceId(s) + ": the session could not be saved");
}

void CloudClient::endSession(Service s, const QString &text)
{
    Side &side = m_sides[s];
    ++side.session;
    side.signedIn = false;
    side.path.clear();
    side.path << Folder();
    m_settings.remove(serviceId(s) + "/on");
    m_settings.sync();
    say(s, text);
}

void CloudClient::onJobDone()
{
    Job *job = m_job;
    m_job = 0;
    if (!job)
        return;
    const Service s = job->service;
    Side &on = m_sides[s];
    if (job->task == List) {
        adopt(s, job->session, job->before, job->state);
        if (job->session == on.session) {
            const bool shown = on.path.last().self.id == job->folder.id; // or the user went on meanwhile
            if (job->signInAgain) {
                endSession(s, job->error);
            } else if (!job->error.isEmpty()) {
                say(s, shown ? job->error : QString());
                // An empty list would look like an empty folder; do not ask again by itself either.
                for (int i = 0; i < on.path.size(); ++i)
                    if (on.path.at(i).self.id == job->folder.id)
                        on.path[i].loaded = true;
            } else {
                qStableSort(job->entries.begin(), job->entries.end(), nameBefore);
                for (int i = 0; i < on.path.size(); ++i)
                    if (on.path.at(i).self.id == job->folder.id) {
                        on.path[i].entries = job->entries;
                        on.path[i].loaded = true;
                    }
                say(s, shown && job->entries.isEmpty() ? tr("This folder is empty.") : QString());
                megaLog(serviceId(s) + QString(": folder loaded, %1 items").arg(job->entries.size()));
            }
        }
    } else if (job->task == SignOut) {
        if (!job->error.isEmpty())
            megaLog(serviceId(s) + ": ending the access: " + job->error);
    } else if (job->task == DropboxCode ? job->error.isEmpty() : job->outcome == AppleSession::Ok) {
        ++on.session;
        on.state = job->state;
        on.signedIn = true;
        on.path.clear();
        on.path << Folder();
        m_settings.setValue(serviceId(s) + "/on", true);
        m_settings.sync();
        if (s == Dropbox)
            endDropboxSignIn();
        else
            endAppleSignIn();
        say(s, cloudSaveState(serviceId(s), on.state) ? QString() : tr("The session could not be saved on the phone, so it ends with the app."));
        megaLog(serviceId(s) + ": signed in");
    } else if (job->task == DropboxCode) {
        if (job->signInAgain)
            endDropboxSignIn(); // the address is used up, too
        say(s, job->error);
    } else if (job->outcome == AppleSession::NeedCode) {
        m_appleSignIn = job->state;
        // "phone" is set once Apple has sent a text message; then only that code counts.
        if (!job->error.isEmpty())
            say(s, job->error);
        else if (!job->state.value("phone").toMap().isEmpty())
            say(s, tr("Apple sent a text message. Enter the code from it; a code shown on a device does not work now."));
        else
            say(s, tr("Apple accepted the password and asked your devices. Enter the newest code; an older one no longer works."));
    } else {
        if (job->task == AppleSignIn)
            endAppleSignIn();
        else
            m_appleSignIn = job->state; // a wrong code can be corrected
        say(s, job->error);
    }
    delete job;
    emit itemsChanged();
    if (!m_waitingCode.isEmpty()) {
        const QString code = m_waitingCode;
        m_waitingCode.clear();
        finishDropbox(code);
    }
    load(false); // a folder that was opened meanwhile, or the first one after signing in
    emit changed();
}

void CloudClient::signOut()
{
    if (m_job || !signedIn())
        return;
    for (int i = m_queue.size() - 1; i >= 0; --i)
        if (m_queue.at(i).service == m_current) {
            m_queue.removeAt(i);
            --m_total;
        }
    if (m_download && m_download->service == m_current)
        m_download->cancel = 1;
    Job *job = newJob(SignOut);
    // Apple's session file holds the trust for this phone; without it the next sign-in wants a code.
    QFile::remove(cloudStateFile(service()));
    side().state.clear();
    endSession(m_current, QString());
    megaLog(service() + ": signed out");
    emit itemsChanged();
    start(job);
}

// ---- Dropbox sign-in ----

QString CloudClient::appKey() const
{
    const QString own = m_settings.value("dropbox/key").toString();
    return own.isEmpty() ? QString::fromLatin1(DROPBOX_APP_KEY) : own;
}

void CloudClient::setAppKey(const QString &key)
{
    const QString k = key.trimmed();
    if (!QRegExp("[A-Za-z0-9]{8,40}").exactMatch(k)) {
        say(Dropbox, tr("An app key has only letters and digits, usually 15."));
    } else {
        m_settings.setValue("dropbox/key", k);
        m_settings.sync();
        say(Dropbox, QString());
    }
    emit changed();
}

void CloudClient::startDropbox()
{
    if (appKey().isEmpty())
        return;
    QString verifier;
    const QString url = DropboxApi::authorizeUrl(appKey(), &verifier);
    if (url.isEmpty()) {
        say(Dropbox, tr("The phone could not create a random number."));
    } else {
        m_settings.setValue("dropbox/url", url);
        m_settings.setValue("dropbox/verifier", verifier);
        m_settings.sync();
        showAuth(url);
        say(Dropbox, QString());
    }
    emit changed();
}

void CloudClient::showAuth(const QString &url)
{
    m_authUrl = url;
    m_inBrowser = false;
    // On a Wi-Fi the code leads to a page on this phone where the answer can be pasted.
    const QString address = CodePage::wifiAddress();
    m_authLocal = !address.isEmpty() && m_codePage->open(address, url);
    drawQr(m_authLocal ? QString("http://%1:%2%3").arg(address).arg(m_codePage->serverPort()).arg(m_codePage->path()) : url);
    megaLog(QString("dropbox: sign-in page ") + (m_authLocal ? "on the Wi-Fi" : "without Wi-Fi"));
}

void CloudClient::showDirectCode()
{
    if (m_authUrl.isEmpty())
        return;
    m_codePage->close();
    m_authLocal = false;
    drawQr(m_authUrl);
    emit changed();
}

void CloudClient::drawQr(const QString &address)
{
    m_authImage.clear();
    QDir home(QDir::homePath());
    const QStringList old = home.entryList(QStringList("signin-*.png"), QDir::Files);
    for (int i = 0; i < old.size(); ++i)
        home.remove(old.at(i));
    const QByteArray text = address.toLatin1();
    QVector<uint8_t> temp(qrcodegen_BUFFER_LEN_MAX), qr(qrcodegen_BUFFER_LEN_MAX);
    if (!qrcodegen_encodeText(text.constData(), temp.data(), qr.data(), qrcodegen_Ecc_LOW,
                              qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return;
    const int size = qrcodegen_getSize(qr.data()), border = 4, scale = 8;
    QImage img((size + 2 * border) * scale, (size + 2 * border) * scale, QImage::Format_RGB32);
    img.fill(0xffffffff);
    for (int y = 0; y < size * scale; ++y)
        for (int x = 0; x < size * scale; ++x)
            if (qrcodegen_getModule(qr.data(), x / scale, y / scale))
                img.setPixel(border * scale + x, border * scale + y, 0xff000000);
    // A new name each time, the image view keeps old pictures by name.
    const QString path = QDir::homePath() + "/signin-" + QString::number(QDateTime::currentMSecsSinceEpoch()) + ".png";
    if (img.save(path, "PNG"))
        m_authImage = QUrl::fromLocalFile(path).toString();
}

void CloudClient::endDropboxSignIn()
{
    if (!m_authImage.isEmpty())
        QFile::remove(QUrl(m_authImage).toLocalFile());
    m_codePage->close();
    m_authLocal = m_inBrowser = false;
    m_clipBefore.clear();
    m_waitingCode.clear();
    m_authUrl.clear();
    m_authImage.clear();
    m_settings.remove("dropbox/url");
    m_settings.remove("dropbox/verifier");
    m_settings.sync();
}

static QString clipboardCode()
{
    return CodePage::cleanCode(QString::fromUtf8(bb::system::Clipboard().value("text/plain")));
}

void CloudClient::onCodeArrived(const QString &code)
{
    if (m_job)
        m_waitingCode = code; // onJobDone() goes on
    else
        finishDropbox(code);
}

// Back from the phone's browser: a code copied there is taken over by itself.
void CloudClient::onForeground()
{
    if (!m_inBrowser || m_authUrl.isEmpty() || m_job)
        return;
    const QString code = clipboardCode();
    if (code.isEmpty() || code == m_clipBefore)
        return;
    m_inBrowser = false;
    finishDropbox(code);
}

void CloudClient::pasteDropboxCode()
{
    const QString code = clipboardCode();
    if (!code.isEmpty()) {
        finishDropbox(code);
        return;
    }
    say(Dropbox, tr("There is no Dropbox code on the clipboard. Copy all of it first."));
    emit changed();
}

void CloudClient::openAuthUrl()
{
    m_clipBefore = clipboardCode();
    m_inBrowser = true;
    bb::system::InvokeRequest request;
    request.setTarget("sys.browser");
    request.setAction("bb.action.OPEN");
    request.setUri(QUrl::fromEncoded(m_authUrl.toLatin1()));
    bb::system::InvokeTargetReply *reply = m_invoke->invoke(request);
    if (reply)
        connect(reply, SIGNAL(finished()), reply, SLOT(deleteLater()));
}

void CloudClient::shareAuthUrl()
{
    bb::cascades::Invocation *share = bb::cascades::Invocation::create(
        bb::cascades::InvokeQuery::create().parent(this).mimeType("text/plain").data(m_authUrl.toLatin1()));
    share->setParent(this);
    connect(share, SIGNAL(armed()), this, SLOT(onShareArmed()));
    connect(share, SIGNAL(finished()), share, SLOT(deleteLater()));
}

void CloudClient::onShareArmed()
{
    bb::cascades::Invocation *share = qobject_cast<bb::cascades::Invocation *>(sender());
    if (share)
        share->trigger("bb.action.SHARE");
}

void CloudClient::finishDropbox(const QString &code)
{
    QString c = code;
    c.remove(QRegExp("\\s"));
    if (m_job || m_authUrl.isEmpty())
        return;
    if (c.isEmpty()) {
        say(Dropbox, tr("Type the code from the Dropbox page first."));
        emit changed();
        return;
    }
    Job *job = newJob(DropboxCode);
    job->service = Dropbox;
    job->key = appKey();
    job->code = c;
    job->verifier = m_settings.value("dropbox/verifier").toString();
    say(Dropbox, tr("Signing in…"));
    start(job);
}

// ---- Apple sign-in ----

void CloudClient::signInApple(const QString &account, const QString &password)
{
    const QString name = account.trimmed().toLower();
    if (m_job)
        return;
    if (name.isEmpty() || password.isEmpty()) {
        say(Icloud, tr("Enter your Apple Account and its password."));
        emit changed();
        return;
    }
    m_settings.setValue("icloud/account", name);
    m_settings.sync();
    m_applePassword = password;
    m_appleSignIn.clear();
    Job *job = newJob(AppleSignIn);
    job->service = Icloud;
    job->before = m_sides[Icloud].state;
    job->account = name;
    job->password = password;
    say(Icloud, tr("Talking to Apple… (a few seconds)"));
    start(job);
}

void CloudClient::appleCode(const QString &code)
{
    QString digits = code;
    digits.remove(QRegExp("[^0-9]"));
    if (m_job || m_appleSignIn.isEmpty())
        return;
    if (digits.size() != 6) {
        say(Icloud, tr("Type the six-digit code into the field first."));
        emit changed();
        return;
    }
    Job *job = newJob(AppleCode);
    job->service = Icloud;
    job->before = m_appleSignIn;
    job->code = digits;
    job->password = m_applePassword;
    say(Icloud, tr("Checking the code…"));
    start(job);
}

void CloudClient::askApple(Task task, const QString &text)
{
    if (m_job || m_appleSignIn.isEmpty())
        return;
    Job *job = newJob(task);
    job->service = Icloud;
    job->before = m_appleSignIn;
    say(Icloud, text);
    start(job);
}

void CloudClient::appleSms()
{
    askApple(AppleSms, tr("Asking for a text message…"));
}

void CloudClient::appleNewCode()
{
    askApple(AppleNewCode, tr("Asking your devices for a new code…"));
}

void CloudClient::endAppleSignIn()
{
    m_applePassword.fill('x');
    m_applePassword.clear();
    m_appleSignIn.clear();
}

void CloudClient::cancelSignIn()
{
    if (m_job)
        return;
    if (m_current == Icloud)
        endAppleSignIn();
    else
        endDropboxSignIn();
    say(m_current, QString());
    emit changed();
}

// ---- Downloads ----

void CloudClient::downloadMany(const QVariantList &indexes)
{
    const QList<CloudEntry> &entries = side().path.last().entries;
    int added = 0;
    for (int i = 0; i < indexes.size(); ++i) {
        const int n = indexes.at(i).toInt();
        if (n < 0 || n >= entries.size() || entries.at(n).folder || !entries.at(n).canDownload)
            continue;
        const Waiting w = { m_current, side().session, entries.at(n) };
        m_queue << w;
        ++added;
    }
    if (!added) {
        say(m_current, tr("Only files can be downloaded (folders and online documents are skipped)."));
        emit changed();
        return;
    }
    m_total += added;
    nextDownload();
}

QString CloudClient::prefix() const
{
    return m_total > 1 ? QString("(%1/%2) ").arg(m_done + 1).arg(m_total) : QString();
}

void CloudClient::nextDownload()
{
    if (m_download)
        return;
    if (!m_queue.isEmpty()) {
        const Waiting next = m_queue.takeFirst();
        m_download = new Download;
        m_download->service = next.service;
        m_download->session = next.session;
        m_download->before = m_sides[next.service].state;
        m_download->file = next.file;
        m_download->path = freeDownloadPath(next.file.name);
        m_downloadText = prefix() + tr("Downloading %1…").arg(next.file.name);
        m_progressTimer.start();
        m_downloadWatcher.setFuture(QtConcurrent::run(&CloudClient::runDownload, m_download));
    } else {
        if (m_total > 1)
            m_downloadText = m_failed == 0 ? tr("Done: %1 files.").arg(m_total)
                : tr("Done: %1 of %2 files, %3 failed (last error: %4).").arg(m_total - m_failed).arg(m_total).arg(m_failed).arg(m_lastError);
        m_total = m_done = m_failed = 0;
    }
    emit downloadChanged();
}

void CloudClient::onProgressTick()
{
    if (!m_download)
        return;
    const qint64 done = qint64(int(m_download->progress)) * 1024, size = m_download->file.size;
    m_downloadText = prefix() + tr("Downloading %1: %2").arg(m_download->file.name, sizeText(done));
    if (size > 0)
        m_downloadText += tr(" of %1 (%2%)").arg(sizeText(size)).arg(int(qMin(done * 100 / size, qint64(100))));
    emit downloadChanged();
}

void CloudClient::onDownloadDone()
{
    m_progressTimer.stop();
    Download *job = m_download;
    m_download = 0;
    if (!job)
        return;
    const Service s = job->service;
    ++m_done;
    adopt(s, job->session, job->before, job->state);
    if (job->error.isEmpty()) {
        m_lastDownload = job->path;
        m_downloadText = tr("Saved to Downloads: %1").arg(QFileInfo(job->path).fileName());
        megaLog(serviceId(s) + ": download finished");
    } else {
        ++m_failed;
        m_lastError = job->error;
        m_downloadText = job->error;
        megaLog(serviceId(s) + ": download: " + job->error);
        if (job->signInAgain && job->session == m_sides[s].session) {
            endSession(s, job->error);
            for (int i = m_queue.size() - 1; i >= 0; --i)
                if (m_queue.at(i).service == s) {
                    m_queue.removeAt(i);
                    --m_total;
                }
            emit itemsChanged();
            emit changed();
        }
    }
    delete job;
    nextDownload();
}

void CloudClient::cancelDownload()
{
    m_total -= m_queue.size();
    m_queue.clear();
    if (m_download)
        m_download->cancel = 1;
}

void CloudClient::openLast()
{
    if (m_lastDownload.isEmpty())
        return;
    bb::system::InvokeRequest request;
    request.setAction("bb.action.OPEN");
    request.setUri(QUrl::fromLocalFile(m_lastDownload));
    bb::system::InvokeTargetReply *reply = m_invoke->invoke(request);
    if (reply)
        connect(reply, SIGNAL(finished()), this, SLOT(onOpenAnswered()));
}

void CloudClient::onOpenAnswered()
{
    bb::system::InvokeTargetReply *reply = qobject_cast<bb::system::InvokeTargetReply *>(sender());
    if (!reply)
        return;
    if (reply->error() != bb::system::InvokeReplyError::None) {
        say(m_current, tr("No app on the phone opens this file. It is in Downloads."));
        emit changed();
    }
    reply->deleteLater();
}
