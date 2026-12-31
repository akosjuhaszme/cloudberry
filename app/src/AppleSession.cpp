// SPDX-License-Identifier: MIT
#include "AppleSession.h"
#include "AppleCrypto.h"
#include "CloudJson.h"

#include <QRegExp>
#include <QUrl>
#include <QVariantList>
#include <bb/data/JsonDataAccess>

#include <unistd.h>

static const char *kAuthHost = "idmsa.apple.com";
static const char *kSetupHost = "setup.icloud.com";
static const char *kHome = "https://www.icloud.com";
// What icloud.com's own sign-in page sends; Apple's sign-in answers only known values.
static const char *kWidget = "d39ba9916b7251055b22c7f910e2ea796ee65e98b2ddecea8f5dde8d9d1a815d";
static const char *kAgent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
                            "(KHTML, like Gecko) Version/18.3.1 Safari/605.1.15";
static const char *kBuild = "clientBuildNumber=2534Project66&clientMasteringNumber=2534B22";

static QByteArray base64(const std::string &s)
{
    return QByteArray(s.data(), int(s.size())).toBase64();
}

static std::string unbase64(const QVariant &v)
{
    const QByteArray b = QByteArray::fromBase64(v.toString().toLatin1());
    return std::string(b.constData(), b.size());
}

static std::string utf8(const QString &s)
{
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), b.size());
}

static QVariantMap pair(const char *a, const QVariant &av, const char *b = 0, const QVariant &bv = QVariant())
{
    QVariantMap m;
    m.insert(a, av);
    if (b)
        m.insert(b, bv);
    return m;
}

static bool isUnder(const QString &host, const QString &domain)
{
    return host == domain || host.endsWith("." + domain);
}

AppleSession::AppleSession(CloudHttp *http, const QVariantMap &state)
    : m_http(http), m_state(state)
{
    if (m_state.value("client").toString().isEmpty()) {
        const std::string random = randomBytes(16);
        QString id = QString::fromLatin1(QByteArray(random.data(), int(random.size())).toHex()).leftJustified(32, '0');
        id.insert(20, '-').insert(16, '-').insert(12, '-').insert(8, '-');
        m_state.insert("client", id);
    }
}

// Cookies are kept as "domain|name" -> value.
void AppleSession::keepCookies(const QString &host, const QString &line)
{
    const QStringList parts = line.split(';');
    const int eq = parts.first().indexOf('=');
    if (eq <= 0)
        return;
    const QString name = parts.first().left(eq).trimmed(), value = parts.first().mid(eq + 1).trimmed();
    QString domain = host;
    bool expired = value.isEmpty();
    for (int i = 1; i < parts.size(); ++i) {
        const QString key = parts.at(i).section('=', 0, 0).trimmed().toLower();
        const QString v = parts.at(i).section('=', 1).trimmed();
        if (key == "domain" && !v.isEmpty())
            domain = v.startsWith('.') ? v.mid(1).toLower() : v.toLower();
        else if (key == "max-age")
            expired = expired || v.toInt() <= 0;
        else if (key == "expires")
            expired = expired || v.contains(QRegExp("[ -]1970 "));
    }
    if (!isUnder(host, domain) || !domain.contains('.'))
        return;
    QVariantMap cookies = m_state.value("cookies").toMap();
    if (expired)
        cookies.remove(domain + "|" + name);
    else
        cookies.insert(domain + "|" + name, value);
    m_state.insert("cookies", cookies);
}

QString AppleSession::cookiesFor(const QString &host) const
{
    QStringList list;
    const QVariantMap cookies = m_state.value("cookies").toMap();
    for (QVariantMap::const_iterator it = cookies.constBegin(); it != cookies.constEnd(); ++it)
        if (isUnder(host, it.key().section('|', 0, 0)))
            list << it.key().section('|', 1) + "=" + it.value().toString();
    return list.join("; ");
}

AppleSession::Reply AppleSession::send(const char *method, const QString &host, const QString &path,
                                       const QStringList &headers, const QByteArray &body, TlsSink sink, void *sinkCtx)
{
    Reply reply;
    // The addresses of the services come from Apple's answers.
    if (!isUnder(host, "apple.com") && !isUnder(host, "icloud.com") && !isUnder(host, "icloud-content.com")) {
        reply.error = "unexpected server " + host;
        return reply;
    }
    std::vector<std::string> lines;
    for (int i = 0; i < headers.size(); ++i)
        lines.push_back(utf8(headers.at(i)));
    lines.push_back(std::string("User-Agent: ") + kAgent);
    const QString cookies = cookiesFor(host);
    if (!cookies.isEmpty())
        lines.push_back(utf8("Cookie: " + cookies));
    lines.push_back("Content-Type: application/json");
    const TlsHttpResult r = m_http->request(method, utf8(host), utf8(path), lines, std::string(body.constData(), body.size()), sink, sinkCtx);

    reply.status = r.error.empty() ? r.status : 0;
    reply.error = QString::fromUtf8(r.error.c_str());
    reply.truncated = r.truncated;
    reply.sized = r.sized;
    reply.body = QByteArray(r.body.data(), int(r.body.size()));
    const QStringList head = QString::fromLatin1(r.headers.data(), int(r.headers.size())).split("\r\n");
    for (int i = 1; i < head.size(); ++i) {
        const QString name = head.at(i).section(':', 0, 0).trimmed().toLower();
        const QString value = head.at(i).section(':', 1).trimmed();
        if (name == "set-cookie")
            keepCookies(host, value);
        else
            reply.headers.insert(name, value);
    }
    const QByteArray text = reply.body.trimmed();
    if (text.startsWith('{') || text.startsWith('[')) {
        bb::data::JsonDataAccess access;
        const QVariant v = access.loadFromBuffer(reply.body);
        if (!access.hasError())
            reply.json = text.startsWith('{') ? v.toMap() : v.toList().value(0).toMap();
    }
    static const char *const kept[][2] = {
        { "scnt", "scnt" }, { "x-apple-id-session-id", "session" }, { "x-apple-session-token", "token" },
        { "x-apple-twosv-trust-token", "trust" }, { "x-apple-id-account-country", "country" },
        { "x-apple-auth-attributes", "attributes" }
    };
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; ++i)
        if (host == kAuthHost && !reply.headers.value(kept[i][0]).isEmpty())
            m_state.insert(kept[i][1], reply.headers.value(kept[i][0]));
    return reply;
}

static QString appleCodeOf(const AppleSession::Reply &r)
{
    QVariantList errors = r.json.value("serviceErrors").toList();
    if (errors.isEmpty())
        errors = r.json.value("service_errors").toList();
    return errors.isEmpty() ? QString() : errors.first().toMap().value("code").toString();
}

// No connection, or a fault on Apple's side: asking once more can help.
static bool passing(const AppleSession::Reply &r)
{
    return r.status == 0 || r.status >= 500;
}

void AppleSession::note(const QString &path, const Reply &r)
{
    const QString code = appleCodeOf(r);
    m_trace << (path.isEmpty() ? QString("/") : path.section('?', 0, 0)) + " " + QString::number(r.status)
        + (code.isEmpty() ? QString() : " (" + code + ")") + (r.error.isEmpty() ? QString() : " " + r.error);
}

AppleSession::Reply AppleSession::auth(const char *method, const QString &path, const QVariant &json, bool srp)
{
    const QString client = "auth-" + m_state.value("client").toString();
    // The two password steps accept only their own server as the origin, the others only icloud.com.
    const QString origin = srp ? QString("https://") + kAuthHost : QString(kHome);
    QStringList h;
    h << "Accept: application/json"
      << "Origin: " + origin << "Referer: " + origin + "/"
      << QString("X-Apple-OAuth-Client-Id: ") + kWidget << QString("X-Apple-Widget-Key: ") + kWidget
      << "X-Apple-OAuth-Client-Type: firstPartyAuth"
      << QString("X-Apple-OAuth-Redirect-URI: ") + kHome
      << "X-Apple-OAuth-Require-Grant-Code: true" << "X-Apple-OAuth-Response-Mode: web_message"
      << "X-Apple-OAuth-Response-Type: code"
      << "X-Apple-OAuth-State: " + client << "X-Apple-Frame-Id: " + client;
    static const char *const sent[][2] = {
        { "scnt", "scnt" }, { "session", "X-Apple-ID-Session-Id" }, { "attributes", "X-Apple-Auth-Attributes" }
    };
    for (size_t i = 0; i < sizeof sent / sizeof sent[0]; ++i)
        if (!m_state.value(sent[i][0]).toString().isEmpty())
            h << QString(sent[i][1]) + ": " + m_state.value(sent[i][0]).toString();
    const Reply r = send(method, kAuthHost, "/appleauth/auth" + path, h, json.isValid() ? cloudJson(json) : QByteArray());
    note(path, r);
    return r;
}

AppleSession::Reply AppleSession::setup(const QString &path, const QVariant &json)
{
    QStringList h;
    h << "Accept: application/json" << QString("Origin: ") + kHome << QString("Referer: ") + kHome + "/";
    const Reply r = send("POST", kSetupHost, "/setup/ws/1" + path, h, cloudJson(json));
    note(path, r);
    return r;
}

// Apple's own words may name the account, so only its error code is shown.
AppleSession::Outcome AppleSession::fail(const QString &what, const Reply &r)
{
    const QString code = appleCodeOf(r);
    if (!r.error.isEmpty())
        m_error = what + ": " + r.error;
    else if (code == "-20209")
        m_error = "Apple has locked this account for security reasons. Unlock it at iforgot.apple.com.";
    else if (code == "-21669")
        m_error = "Wrong code. Only the newest code works; if in doubt, ask for a new one below.";
    else if (r.status == 429)
        m_error = "Apple asks to wait before trying again. Leave it for an hour.";
    else
        m_error = what + QString(": HTTP %1").arg(r.status) + (code.isEmpty() ? QString() : ", Apple code " + code);
    return Failed;
}

bool AppleSession::challenge(const Reply &r, const QString &user, const QString &password, const std::string &a, QVariantMap *proof)
{
    SrpProof p;
    if (!srpProve(utf8(user), utf8(password), utf8(r.json.value("protocol").toString()), unbase64(r.json.value("salt")),
                  unbase64(r.json.value("b")), r.json.value("iteration").toUInt(), a, &p)) {
        m_error = "Apple's sign-in question could not be understood.";
        return false;
    }
    proof->insert("c", r.json.value("c"));
    proof->insert("m1", QString::fromLatin1(base64(p.m1)));
    proof->insert("m2", QString::fromLatin1(base64(p.m2)));
    proof->insert("k", QString::fromLatin1(base64(p.key)));
    return true;
}

static bool wantsEscrow(const QMap<QString, QString> &headers)
{
    return headers.contains("x-apple-edp") || headers.contains("x-apple-pdp");
}

// The first question, before the password matters, so it can be asked again safely.
AppleSession::Reply AppleSession::startSignIn(const QString &appleId, std::string *a)
{
    QVariantList protocols;
    protocols << "s2k" << "s2k_fo";
    Reply r;
    for (int attempt = 0; attempt < 3; ++attempt) {
        *a = randomBytes(32);
        const std::string publicA = srpPublic(*a);
        if (publicA.empty()) {
            r = Reply();
            r.error = "the phone could not create a random number";
            return r;
        }
        QVariantMap init = pair("accountName", appleId, "protocols", protocols);
        init.insert("a", QString::fromLatin1(base64(publicA)));
        r = auth("POST", "/signin/init", init, true);
        if (r.ok() || r.status == 429 || r.headers.contains("retry-after") || appleCodeOf(r) == "-20209")
            break;
        // Apple refuses the first request of some accounts and takes the second. After that,
        // open the sign-in page first, as a browser does.
        if (attempt == 1) {
            const QString client = "auth-" + m_state.value("client").toString();
            auth("GET", "/authorize/signin?frame_id=" + client + "&iframeid=" + client + "&state=" + client
                 + "&skVersion=7&client_id=" + kWidget + "&redirect_uri=" + QString::fromLatin1(QUrl::toPercentEncoding(kHome))
                 + "&response_type=code&response_mode=web_message&authVersion=latest", QVariant());
        } else if (attempt == 0 && passing(r)) {
            sleep(1);
        }
    }
    return r;
}

AppleSession::Outcome AppleSession::signIn(const QString &appleId, const QString &password)
{
    static const char *const old[] = { "scnt", "session", "token", "attributes", "phone", "accepted" };
    for (size_t i = 0; i < sizeof old / sizeof old[0]; ++i)
        m_state.remove(old[i]);
    if (m_state.value("account").toString() != appleId) { // nothing of another account
        const QVariant client = m_state.value("client");
        m_state.clear();
        m_state.insert("client", client);
        m_state.insert("account", appleId);
    }

    std::string a;
    Reply r = startSignIn(appleId, &a);
    if (!r.ok())
        return fail("Starting the sign-in", r);

    QVariantMap proof;
    if (!challenge(r, appleId, password, a, &proof))
        return Failed;
    proof.remove("k"); // only the escrow step has it
    proof.insert("accountName", appleId);
    proof.insert("rememberMe", true);
    QVariantList trusted;
    if (!m_state.value("trust").toString().isEmpty())
        trusted << m_state.value("trust");
    proof.insert("trustTokens", trusted);
    r = auth("POST", "/signin/complete?isRememberMeEnabled=true", proof, true);

    if (r.status == 409 && wantsEscrow(r.headers) && !trusted.isEmpty()) {
        const Outcome o = escrow(password);
        return o == Ok ? accountLogin() : o;
    }
    if (r.status == 409)
        return newCode();
    if (r.status == 412) { // an unfinished step in the account, for example new terms
        const Reply repaired = auth("POST", "/repair/complete", QVariantMap());
        if (!repaired.ok()) {
            m_error = "Apple wants you to finish something in your account first. Sign in at account.apple.com once.";
            return Failed;
        }
        return accountLogin();
    }
    if (r.status == 401 || (r.status == 403 && !r.body.contains("-20209"))) {
        fail("Sign-in", r);
        if (!r.body.contains("-20209"))
            m_error = "Apple did not accept this Apple Account and password.";
        return Failed;
    }
    return r.ok() ? accountLogin() : fail("Finishing the sign-in", r);
}

AppleSession::Outcome AppleSession::newCode()
{
    m_state.remove("phone"); // the code of a text message no longer counts
    m_state.remove("accepted");
    // If it fails, a text message still works.
    const Reply pushed = auth("PUT", "/verify/trusteddevice/securitycode", QVariant());
    if (!pushed.ok())
        fail("Asking for the code", pushed);
    else
        m_error.clear();
    return NeedCode;
}

// Some accounts have to prove the password once more, for their end-to-end encrypted data.
AppleSession::Outcome AppleSession::escrow(const QString &password)
{
    QVariantList protocols;
    protocols << "s2k" << "s2k_fo";
    const std::string a = randomBytes(32);
    QVariantMap init = pair("accountName", QString(""), "protocols", protocols);
    init.insert("a", QString::fromLatin1(base64(srpPublic(a))));
    Reply r = auth("POST", "/escrow/init", init, true);
    if (!r.ok())
        return fail("Confirming the password", r);
    QVariantMap proof;
    if (!challenge(r, QString(), password, a, &proof))
        return Failed;
    r = auth("POST", "/escrow/complete", proof, true);
    return r.ok() ? Ok : fail("Confirming the password", r);
}

// The first phone number Apple offers, wherever it is in the answer.
static QVariantMap findPhone(const QVariant &v, int depth)
{
    if (depth > 6)
        return QVariantMap();
    if (v.type() == QVariant::List) {
        const QVariantList list = v.toList();
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap found = findPhone(list.at(i), depth + 1);
            if (!found.isEmpty())
                return found;
        }
        return QVariantMap();
    }
    const QVariantMap m = v.toMap();
    if (m.contains("id") && (m.contains("numberWithDialCode") || m.contains("obfuscatedNumber")))
        return m;
    for (QVariantMap::const_iterator it = m.constBegin(); it != m.constEnd(); ++it) {
        const QVariantMap found = findPhone(it.value(), depth + 1);
        if (!found.isEmpty())
            return found;
    }
    return QVariantMap();
}

AppleSession::Outcome AppleSession::sendSms()
{
    const Reply options = auth("GET", QString(), QVariant());
    const QVariantMap phone = findPhone(options.json, 0);
    if (phone.isEmpty()) {
        if (options.ok())
            m_error = "Apple named no phone number for this account.";
        else
            fail("Asking for the phone number", options);
        return Failed;
    }
    QVariantMap number = pair("id", phone.value("id"));
    if (phone.contains("nonFTEU"))
        number.insert("nonFTEU", phone.value("nonFTEU"));
    const QVariantMap body = pair("phoneNumber", number, "mode", QString("sms"));
    const Reply r = auth("PUT", "/verify/phone", body);
    if (!r.ok())
        return fail("Asking for a text message", r);
    m_state.insert("phone", number);
    return NeedCode;
}

AppleSession::Outcome AppleSession::submitCode(const QString &code, const QString &password)
{
    if (m_state.value("accepted").toBool()) // only the steps after the code failed
        return finish(password);
    const QVariantMap phone = m_state.value("phone").toMap();
    QVariantMap body = pair("securityCode", pair("code", code));
    if (!phone.isEmpty()) {
        body.insert("phoneNumber", phone);
        body.insert("mode", QString("sms"));
    }
    const Reply r = auth("POST", phone.isEmpty() ? "/verify/trusteddevice/securitycode" : "/verify/phone/securitycode", body);
    // Apple answers a right code with 409 or 412 too, if it wants another step.
    const bool accepted = r.ok()
        || (r.status == 409 && r.json.value("securityCode").toMap().value("valid").toBool())
        || (r.status == 412 && r.headers.contains("x-apple-repair-session-token"));
    if (!accepted)
        return fail("Checking the code", r);
    if (wantsEscrow(r.headers)) {
        const Outcome o = escrow(password);
        if (o != Ok)
            return o;
    }
    m_state.remove("phone");
    m_state.insert("accepted", true); // it works only once
    return finish(password);
}

// After the right code. If Apple does not open iCloud at once, a new sign-in does it: this
// phone is trusted by then, so it needs no other code.
AppleSession::Outcome AppleSession::finish(const QString &password)
{
    const Outcome o = trust();
    if (o != SignInAgain || m_state.value("trust").toString().isEmpty())
        return o;
    return signIn(m_state.value("account").toString(), password);
}

// Lets the next sign-ins go without a code.
AppleSession::Outcome AppleSession::trust()
{
    Reply r = auth("GET", "/2sv/trust", QVariant());
    if (passing(r)) {
        sleep(1);
        r = auth("GET", "/2sv/trust", QVariant());
    }
    if (!r.ok())
        return fail("Registering this phone", r);
    return accountLogin();
}

// Takes over the addresses of the services; false if Apple named none.
bool AppleSession::absorb(const QVariantMap &account)
{
    const QVariantMap info = account.value("dsInfo").toMap();
    if (!info.value("dsid").toString().isEmpty())
        m_state.insert("dsid", info.value("dsid").toString());
    static const char *const services[] = { "drivews", "docws" };
    bool all = true;
    for (size_t i = 0; i < sizeof services / sizeof services[0]; ++i) {
        const QString url = account.value("webservices").toMap().value(services[i]).toMap().value("url").toString();
        if (url.startsWith("https://"))
            m_state.insert(services[i], url.mid(8).section('/', 0, 0).remove(":443"));
        all = all && !m_state.value(services[i]).toString().isEmpty();
    }
    return all && !m_state.value("dsid").toString().isEmpty();
}

AppleSession::Outcome AppleSession::accountLogin()
{
    QVariantMap body = pair("accountCountryCode", m_state.value("country").toString(),
                            "dsWebAuthToken", m_state.value("token").toString());
    body.insert("extended_login", true);
    body.insert("trustToken", m_state.value("trust").toString());
    Reply r = setup("/accountLogin", body);
    if (passing(r)) {
        sleep(1);
        r = setup("/accountLogin", body);
    }
    if (!r.ok()) {
        if (r.json.contains("domainToUse")) {
            m_error = "Apple keeps this account on its servers for mainland China, which CloudBerry does not support.";
            return Failed;
        }
        fail("Opening iCloud", r);
        return r.status == 401 || r.status == 403 || r.status == 409 || r.status == 421 ? SignInAgain : Failed;
    }
    if (r.json.value("termsUpdateNeeded").toBool()) {
        m_error = "Apple has new iCloud terms. Accept them once at icloud.com, then try again.";
        return Failed;
    }
    if (!absorb(r.json)) {
        m_error = "This account has no iCloud Drive.";
        return Failed;
    }
    // The sign-in itself is over; what remains renews the session.
    static const char *const old[] = { "scnt", "session", "attributes", "accepted" };
    for (size_t i = 0; i < sizeof old / sizeof old[0]; ++i)
        m_state.remove(old[i]);
    return Ok;
}

AppleSession::Outcome AppleSession::open()
{
    if (m_state.value("token").toString().isEmpty())
        return SignInAgain;
    const Reply r = setup("/validate", QVariant()) /* sends null */;
    if (r.ok() && absorb(r.json))
        return Ok;
    if (r.status == 0 || r.status == 429 || r.status >= 500)
        return fail("Checking the iCloud session", r);
    return accountLogin();
}

AppleSession::Reply AppleSession::service(const char *method, const char *name, const QString &path, const QVariant &json)
{
    QStringList h;
    h << "Accept: application/json" << QString("Origin: ") + kHome << QString("Referer: ") + kHome + "/";
    const QString full = path + (path.contains('?') ? "&" : "?") + kBuild + "&clientId=" + m_state.value("client").toString()
        + "&dsid=" + m_state.value("dsid").toString();
    const QByteArray body = json.isValid() ? cloudJson(json) : QByteArray();
    Reply r = send(method, m_state.value(name).toString(), full, h, body);
    // A service may refuse the cookies although Apple's session check accepts them.
    if (r.status == 401 || r.status == 421) {
        const Reply refused = r;
        if (accountLogin() == Ok)
            r = send(method, m_state.value(name).toString(), full, h, body);
        if (!r.ok())
            return refused;
    }
    return r;
}

AppleSession::Reply AppleSession::content(const QString &url, TlsSink sink, void *sinkCtx)
{
    QStringList h;
    h << QString("Origin: ") + kHome << QString("Referer: ") + kHome + "/";
    QString next = url;
    Reply r;
    for (int hop = 0; hop < 4; ++hop) {
        if (!next.startsWith("https://")) {
            r = Reply();
            r.error = "Apple named no usable address for the file";
            return r;
        }
        const QString host = next.mid(8).section('/', 0, 0).remove(":443");
        r = send("GET", host, "/" + next.mid(8).section('/', 1), h, QByteArray(), sink, sinkCtx);
        if (r.status < 301 || r.status > 308 || r.status == 304)
            break;
        next = r.headers.value("location");
    }
    return r;
}

bool AppleSession::webAccessOff()
{
    const Reply r = setup("/requestWebAccessState", QVariantMap());
    return r.ok() && r.json.value("isICDRSDisabled").toBool();
}
