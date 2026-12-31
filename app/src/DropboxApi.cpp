// SPDX-License-Identifier: MIT
#include "DropboxApi.h"
#include "AppleCrypto.h"
#include "CloudJson.h"

#include <QFile>
#include <QObject>
#include <QUrl>
#include <bb/data/JsonDataAccess>

#include <mbedtls/sha256.h>

static const char *kApi = "api.dropboxapi.com";
static const char *kContent = "content.dropboxapi.com";
static const char *kForm = "application/x-www-form-urlencoded";
static const int kPage = 1000;
static const int kMaxPages = 20;

static QVariantMap parse(const std::string &body)
{
    bb::data::JsonDataAccess json;
    const QVariant v = json.loadFromBuffer(QByteArray(body.data(), int(body.size())));
    return json.hasError() ? QVariantMap() : v.toMap();
}

static QByteArray base64Url(const std::string &s)
{
    QByteArray b = QByteArray(s.data(), int(s.size())).toBase64();
    b.replace('+', '-').replace('/', '_').replace("=", "");
    return b;
}

static QByteArray field(const char *name, const QString &value)
{
    return QByteArray(name) + "=" + QUrl::toPercentEncoding(value);
}

QString DropboxApi::authorizeUrl(const QString &appKey, QString *verifier)
{
    const std::string random = randomBytes(32);
    if (random.empty())
        return QString();
    const QByteArray v = base64Url(random); // 43 characters
    unsigned char hash[32];
    if (mbedtls_sha256(reinterpret_cast<const unsigned char *>(v.constData()), size_t(v.size()), hash, 0) != 0)
        return QString();
    *verifier = QString::fromLatin1(v);
    // Read only: the app asks for nothing that could change a file.
    return QString::fromLatin1("https://www.dropbox.com/oauth2/authorize?" + field("client_id", appKey)
        + "&response_type=code&token_access_type=offline&code_challenge_method=S256&code_challenge="
        + base64Url(std::string(reinterpret_cast<const char *>(hash), sizeof hash))
        + "&scope=files.metadata.read%20files.content.read");
}

TlsHttpResult DropboxApi::post(const char *host, const char *path, const char *type, const QByteArray &body,
                               const QByteArray &arg, TlsSink sink, void *sinkCtx)
{
    std::vector<std::string> headers;
    headers.push_back("User-Agent: CloudBerry (BlackBerry 10)");
    if (type != kForm)
        headers.push_back("Authorization: Bearer " + std::string(m_state.value("access").toString().toLatin1().constData()));
    if (*type)
        headers.push_back(std::string("Content-Type: ") + type);
    if (!arg.isEmpty())
        headers.push_back("Dropbox-API-Arg: " + std::string(arg.constData(), size_t(arg.size())));
    return m_http->request("POST", host, path, headers, std::string(body.constData(), size_t(body.size())), sink, sinkCtx);
}

QString DropboxApi::token(const QByteArray &form)
{
    const TlsHttpResult r = post(kApi, "/oauth2/token", kForm, form, QByteArray(), 0, 0);
    if (!r.error.empty())
        return QString::fromUtf8(r.error.c_str());
    const QVariantMap m = parse(r.body);
    if (r.status == 200 && !m.value("access_token").toString().isEmpty()) {
        m_state.insert("access", m.value("access_token"));
        m_state.insert("until", QDateTime::currentDateTime().toTime_t() + qMax(60, m.value("expires_in").toInt()) - 60);
        if (!m.value("refresh_token").toString().isEmpty())
            m_state.insert("refresh", m.value("refresh_token"));
        return QString();
    }
    const QString code = m.value("error").toString();
    if (code == "invalid_grant") {
        m_signInAgain = true;
        return QObject::tr("Dropbox did not accept this code. Each code works once and only for a short time; ask for a new one.");
    }
    return QObject::tr("Dropbox sign-in failed (HTTP %1).").arg(r.status) + (code.isEmpty() ? QString() : " " + code);
}

QString DropboxApi::signIn(const QString &appKey, const QString &code, const QString &verifier)
{
    m_state.clear();
    m_state.insert("key", appKey);
    const QString error = token("grant_type=authorization_code&" + field("code", code) + "&" + field("client_id", appKey)
                                + "&" + field("code_verifier", verifier));
    if (error.isEmpty() && m_state.value("refresh").toString().isEmpty())
        return QObject::tr("Dropbox gave no lasting access. Try to sign in again.");
    return error;
}

QString DropboxApi::refresh()
{
    const QString error = token("grant_type=refresh_token&" + field("refresh_token", m_state.value("refresh").toString())
                                + "&" + field("client_id", m_state.value("key").toString()));
    return m_signInAgain ? QObject::tr("Dropbox ended the access. Sign in again.") : error;
}

// API calls take the argument as the body, content calls in a header.
TlsHttpResult DropboxApi::call(const char *host, const char *path, const QVariant &arg, TlsSink sink, void *sinkCtx)
{
    const bool content = host == kContent;
    TlsHttpResult r;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (attempt || m_state.value("until").toUInt() <= QDateTime::currentDateTime().toTime_t()) {
            const QString error = refresh();
            if (!error.isEmpty()) {
                r = TlsHttpResult();
                r.error = std::string(error.toUtf8().constData());
                return r;
            }
        }
        const QByteArray json = cloudJson(arg);
        r = post(host, path, content ? "" : "application/json", content ? QByteArray() : json,
                 content ? json : QByteArray(), sink, sinkCtx);
        if (r.status != 401)
            break;
    }
    return r;
}

QString DropboxApi::errorText(const TlsHttpResult &r)
{
    if (!r.error.empty())
        return QString::fromUtf8(r.error.c_str());
    const QString summary = parse(r.body).value("error_summary").toString();
    if (summary.startsWith("missing_scope"))
        return QObject::tr("The Dropbox app has no right to read files. Switch on files.metadata.read and files.content.read for it, then sign in again.");
    if (r.status == 401) {
        m_signInAgain = true;
        return QObject::tr("Dropbox ended the access. Sign in again.");
    }
    if (r.status == 429)
        return QObject::tr("Dropbox asks to wait a little before trying again.");
    if (r.status >= 500)
        return QObject::tr("Dropbox is temporarily unavailable (HTTP %1).").arg(r.status);
    if (summary.startsWith("path/not_found"))
        return QObject::tr("This item is no longer in Dropbox. Refresh the list.");
    if (summary.startsWith("path/restricted_content"))
        return QObject::tr("Dropbox does not hand out this file (restricted content).");
    return QObject::tr("Dropbox error (HTTP %1).").arg(r.status) + (summary.isEmpty() ? QString() : " " + summary.section('/', 0, 1));
}

QString DropboxApi::signOut()
{
    const TlsHttpResult r = call(kApi, "/2/auth/token/revoke", QVariant());
    return r.status == 200 ? QString() : errorText(r);
}

QString DropboxApi::list(const CloudEntry &folder, QList<CloudEntry> *entries)
{
    m_signInAgain = false;
    QVariantMap arg;
    arg.insert("path", folder.id);
    arg.insert("limit", kPage);
    const char *path = "/2/files/list_folder";
    for (int page = 0; page < kMaxPages; ++page) {
        const TlsHttpResult r = call(kApi, path, arg);
        const QVariantMap m = parse(r.body);
        if (!r.error.empty() || r.status != 200)
            return errorText(r);
        if (!m.contains("entries"))
            return QObject::tr("Dropbox's answer could not be read.");
        const QVariantList list = m.value("entries").toList();
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap item = list.at(i).toMap();
            const QString tag = item.value(".tag").toString();
            if (tag != "file" && tag != "folder")
                continue;
            CloudEntry e;
            e.id = item.value("id").toString();
            e.name = item.value("name").toString();
            e.folder = tag == "folder";
            if (!e.folder) {
                e.size = item.value("size").toLongLong();
                e.time = QDateTime::fromString(item.value("client_modified").toString().left(19), Qt::ISODate);
                e.time.setTimeSpec(Qt::UTC);
                e.canDownload = item.value("is_downloadable", true).toBool();
            }
            entries->append(e);
        }
        if (!m.value("has_more").toBool())
            return QString();
        arg.clear();
        arg.insert("cursor", m.value("cursor"));
        path = "/2/files/list_folder/continue";
    }
    return QString(); // more files than the phone can show anyway
}

QString DropboxApi::stream(const CloudEntry &file, TlsSink sink, void *sinkCtx, StreamInfo *info)
{
    m_signInAgain = false;
    QVariantMap arg;
    arg.insert("path", file.id);
    const TlsHttpResult r = call(kContent, "/2/files/download", arg, sink, sinkCtx);
    info->sized = r.sized;
    if (!r.error.empty() || r.status != 200)
        return errorText(r);
    return r.truncated ? QObject::tr("The connection broke off. Try again.") : QString();
}

QString DropboxApi::download(const CloudEntry &file, QString *path, QAtomicInt *progress, QAtomicInt *cancel)
{
    QFile out(*path + ".part");
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QObject::tr("Cannot write %1: %2").arg(out.fileName(), out.errorString());
    FileSink sink = { &out, progress, cancel, 0, false };
    StreamInfo info;
    const QString error = stream(file, fileSink, &sink, &info);
    // The file may have changed since the list was loaded, so the size counts only if the answer named none.
    return finishDownload(sink, error, info.sized ? -1 : file.size, *path);
}
