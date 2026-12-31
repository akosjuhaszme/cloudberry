// SPDX-License-Identifier: MIT
// Dropbox and Apple are played by fake servers. Dropbox's answers have the shape of its
// API specification, Apple's the one documented by pyicloud (MIT).
#include "AppleCrypto.h"
#include "ChunkDecoder.h"
#include "CloudJson.h"
#include "DropboxApi.h"
#include "IcloudDrive.h"
#include "check.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <bb/data/JsonDataAccess>
#include <psa/crypto.h>

static std::string unhex(const char *hex)
{
    const QByteArray b = QByteArray::fromHex(hex);
    return std::string(b.constData(), b.size());
}

static QByteArray hex(const std::string &s) { return QByteArray(s.data(), int(s.size())).toHex(); }

static const char *kB2k =
    "487c73ce4ce5df9637b29204db31664f43b9541a8d16c62224cb5efd8c47967bdf2283ef278b30d5b41f0d37504ce8dbf4f5f5ad7320018792b3a6190d1cce15"
    "ba20205c80af6ec485583754ad1484aa5d9a5e7481f01ede7e9962ef5a8425cd20fa4bf299c8142c95da829e59ab7fae2facd1d0e1c4329f997f4a18b4bcf0d5"
    "3717e1d84b20d2ad43da28d83a4367eb64504d3b1e5474b8edba2a0dd8d0504495031b41a0e78533d22b7ac80961a1d9cc18f77cd2646b2863e062d62dc98f4b"
    "00ab734fbec9c62bc0f15c2b6f152e10f0756be6d15db3cf1e8058fc3ac4c8c96745385e163f5d34ce4c7e49cffaf9c1fe60f801455a1ed8b59497a463bb8425";
static const char *kB2kFo =
    "0f2cb49959b35f6d8f1e2f9777421cb3292432a48231b4ad48e929f6539082ceec8785f207a7757422e43ac1dd80a799626b3b6841da58a2440d7120656da4b3"
    "eb5ada0292d82abebe4f38bf8af0a0f6123767798f13fa3c8a030ec30ba5fa4ff5860e9d208c11c1b16afa9572df4c691fa09fc109a51941a94767f6d5fd8d64"
    "5ffd928039e545505a4c21844e155b7148b0574a267393ca24c6ddd58ecb90b4c7466b4de75fbb43c851840ab8af617ddfc9c4f6e2047f7edeb7e9094aa92cf6"
    "739d539bb520f1700ae18c8594a3aa4600d818897fc33ddd5673fb34cd53162143d57e39d4a15a19121241dff1fe8ad621fd2bf2b3973050a8f79c6744f97580";
static const char *kSalt = "0102030405060708090a0b0c0d0e0f10";

// Expected values made with the independent Python package "srp".
static void testSrp()
{
    std::string a;
    for (int i = 0; i < 8; ++i)
        a += unhex("ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb");
    SrpProof p;
    const std::string pw = "P\xC3\xA4ssword 1";
    CHECK(srpProve("Someone@Example.com", pw, "s2k", unhex(kSalt), unhex(kB2k), 20136, a, &p));
    CHECK(hex(p.m1) == "e2e6747492a1fcf014434faed3726e1befb7f18c3740d463923eb106b4f41dda");
    CHECK(hex(p.m2) == "4450e43143949918d582c6b85cc6449e0d4920ce45a5bebb3dd857981f09626c");
    CHECK(hex(p.key) == "65593642f1fa70eb0ba60459f5abaaf73db74495794307026a8ea7314f121205");
    CHECK(srpProve("someone@example.com", pw, "s2k_fo", unhex(kSalt), unhex(kB2kFo), 20136, a, &p));
    CHECK(hex(p.m1) == "a2f4d91fef7200232b6be10b126e10331acedf57f7ab126c4ff31fc9710d9133");
    CHECK(hex(p.m2) == "83c34044de0acff4d5acb6289bb53919f05b7c64bb038b66c409146865e73492");
    CHECK(!srpProve("x", pw, "s2k", unhex(kSalt), std::string(256, '\0'), 20136, a, &p)); // B = 0
    CHECK(!srpProve("x", pw, "other", unhex(kSalt), unhex(kB2k), 20136, a, &p));
}

static void testJson()
{
    QVariantMap m;
    m.insert("a", QString::fromUtf8("\xC3\xA1\"\\\n"));
    m.insert("b", QVariantList() << 1 << 2.0 << true << QVariant());
    CHECK(cloudJson(m) == "{\"a\":\"\\u00e1\\\"\\\\\\u000a\",\"b\":[1,2,true,null]}");
}

static void testChunks()
{
    const std::string wire = "5;x=1\r\nhello\r\n00A\r\n0123456789\r\n0\r\nTrailer: x\r\n\r\n";
    for (size_t step = 1; step <= wire.size(); ++step) {
        ChunkDecoder d;
        std::string out;
        for (size_t i = 0; i < wire.size(); i += step) {
            CHECK(!d.done() || i > 33);
            CHECK(d.feed(wire.data() + i, std::min(step, wire.size() - i), &out));
        }
        CHECK(d.done() && out == "hello0123456789");
    }
    ChunkDecoder cut, bad;
    std::string out;
    CHECK(cut.feed("5\r\nhel", 6, &out) && !cut.done());
    CHECK(!bad.feed("<html>", 6, &out));
}

struct Fake : public CloudHttp {
    QStringList calls;
    static TlsHttpResult answer(int status, const QByteArray &body, const char *headers = "")
    {
        TlsHttpResult r;
        r.status = status;
        r.headers = std::string("HTTP/1.1 200 X\r\n") + headers;
        r.body = std::string(body.constData(), size_t(body.size()));
        return r;
    }
    // As TlsHttp does it with a sink.
    static TlsHttpResult file(const QByteArray &content, TlsSink sink, void *ctx, bool cut = false)
    {
        CHECK(sink != 0);
        TlsHttpResult r = answer(200, QByteArray());
        r.sized = true;
        r.truncated = cut;
        for (int i = 0; i < content.size() && r.error.empty(); i += 1000)
            if (!sink(content.constData() + i, size_t(qMin(1000, content.size() - i)), ctx))
                r.error = "cancelled";
        return r;
    }
};

static QByteArray content(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(no file)");
}

struct Target {
    QTemporaryDir dir;
    QString path;
    QAtomicInt progress, cancel;
    Target() : path(dir.path() + "/x.bin") {}
    int files() const { return QDir(dir.path()).entryList(QDir::Files).size(); }
};

// ---- Dropbox ----

struct FakeDropbox : public Fake {
    QString challenge, access;
    bool revoked, cut;
    int refreshes;
    FakeDropbox() : access("at-0"), revoked(false), cut(false), refreshes(0) {}

    virtual TlsHttpResult request(const char *method, const std::string &host, const std::string &path,
                                  const std::vector<std::string> &headers, const std::string &body, TlsSink sink, void *ctx)
    {
        QString all;
        for (size_t i = 0; i < headers.size(); ++i)
            all += QString::fromUtf8(headers[i].c_str()) + "\n";
        const QByteArray b(body.data(), int(body.size()));
        calls << QString::fromLatin1(path.c_str());
        CHECK(QByteArray(method) == "POST");
        if (path == "/oauth2/token") {
            CHECK(host == "api.dropboxapi.com" && !all.contains("Authorization"));
            CHECK(all.contains("Content-Type: application/x-www-form-urlencoded\n") && b.contains("client_id=key1"));
            if (b.contains("grant_type=authorization_code")) {
                const QByteArray verifier = b.mid(b.indexOf("code_verifier=") + 14);
                QByteArray hash = QCryptographicHash::hash(verifier, QCryptographicHash::Sha256).toBase64();
                hash.replace('+', '-').replace('/', '_').replace("=", "");
                CHECK(verifier.size() == 43 && QString::fromLatin1(hash) == challenge);
                if (!b.contains("code=a%2Fb"))
                    return answer(400, "{\"error\":\"invalid_grant\",\"error_description\":\"x\"}");
                access = "at-1";
                return answer(200, "{\"access_token\":\"at-1\",\"expires_in\":14400,\"refresh_token\":\"rt-1\",\"token_type\":\"bearer\"}");
            }
            CHECK(b.contains("grant_type=refresh_token") && b.contains("refresh_token=rt-1"));
            if (revoked)
                return answer(400, "{\"error\":\"invalid_grant\"}");
            access = "at-" + QString::number(++refreshes + 1);
            return answer(200, "{\"access_token\":\"" + access.toLatin1() + "\",\"expires_in\":14400}");
        }
        if (!all.contains("Authorization: Bearer " + access + "\n"))
            return answer(401, "{\"error_summary\":\"expired_access_token/..\",\"error\":{\".tag\":\"expired_access_token\"}}");
        if (path == "/2/auth/token/revoke") {
            CHECK(b == "null");
            revoked = true;
            return answer(200, "null");
        }
        if (path == "/2/files/list_folder") {
            CHECK(host == "api.dropboxapi.com" && all.contains("Content-Type: application/json\n"));
            if (b.contains("\"id:gone\""))
                return answer(409, "{\"error_summary\":\"path/not_found/..\"}");
            CHECK(b.contains("\"path\":\"\"") || b.contains("\"path\":\"id:dir\""));
            return answer(200, "{\"entries\":[{\".tag\":\"folder\",\"name\":\"Photos\",\"id\":\"id:dir\"},{\".tag\":\"deleted\",\"name\":\"old\"},"
                "{\".tag\":\"file\",\"name\":\"\xC3\xA1.txt\",\"id\":\"id:f1\",\"client_modified\":\"2026-05-12T15:50:38Z\",\"size\":2500,\"is_downloadable\":true}],"
                "\"cursor\":\"cur\",\"has_more\":true}");
        }
        if (path == "/2/files/list_folder/continue") {
            CHECK(b == "{\"cursor\":\"cur\"}");
            return answer(200, "{\"entries\":[{\".tag\":\"file\",\"name\":\"Doc.paper\",\"id\":\"id:f2\",\"size\":1,\"is_downloadable\":false}],\"cursor\":\"c2\",\"has_more\":false}");
        }
        CHECK(path == "/2/files/download" && host == "content.dropboxapi.com" && b.isEmpty() && !all.contains("Content-Type"));
        CHECK(all.contains("Dropbox-API-Arg: {\"path\":\"id:f1\"}\n"));
        return file(QByteArray(2500, 'd'), sink, ctx, cut);
    }
};

static void testDropbox()
{
    FakeDropbox box;
    QString verifier;
    const QUrl url(DropboxApi::authorizeUrl("key1", &verifier));
    const QStringList query = url.query(QUrl::FullyDecoded).split('&');
    CHECK(url.host() == "www.dropbox.com" && url.path() == "/oauth2/authorize");
    CHECK(query.contains("client_id=key1") && query.contains("response_type=code") && query.contains("token_access_type=offline"));
    CHECK(query.contains("code_challenge_method=S256") && query.contains("scope=files.metadata.read files.content.read"));
    box.challenge = query.filter("code_challenge=").value(0).mid(15);

    DropboxApi wrong(&box, QVariantMap());
    CHECK(!wrong.signIn("key1", "nope", verifier).isEmpty() && wrong.signInAgain());
    DropboxApi first(&box, QVariantMap());
    CHECK(first.signIn("key1", "a/b", verifier).isEmpty());

    bb::data::JsonDataAccess json; // stored and read again
    QVariantMap state = json.loadFromBuffer(cloudJson(first.state())).toMap();
    DropboxApi api(&box, state);
    QList<CloudEntry> list;
    CHECK(api.list(CloudEntry(), &list).isEmpty());
    CHECK(list.size() == 3 && list.at(0).folder && list.at(0).id == "id:dir" && list.at(1).name == QString::fromUtf8("\xC3\xA1.txt"));
    CHECK(list.at(1).size == 2500 && list.at(1).time == QDateTime(QDate(2026, 5, 12), QTime(15, 50, 38), Qt::UTC));
    CHECK(list.at(1).canDownload && !list.at(2).canDownload && box.refreshes == 0);

    // The access token ran out: by the clock, and by Dropbox's answer.
    state.insert("until", 1);
    DropboxApi late(&box, state);
    list.clear();
    CHECK(late.list(CloudEntry(), &list).isEmpty() && list.size() == 3 && box.refreshes == 1);
    CHECK(late.state().value("access").toString() == "at-2" && late.state().value("refresh").toString() == "rt-1");
    box.access = "other";
    CHECK(late.list(list.at(0), &list).isEmpty() && box.refreshes == 2);
    CloudEntry gone;
    gone.id = "id:gone";
    CHECK(late.list(gone, &list).contains("no longer in Dropbox") && !late.signInAgain());

    Target t;
    CHECK(late.download(list.at(1), &t.path, &t.progress, &t.cancel).isEmpty());
    CHECK(content(t.path) == QByteArray(2500, 'd') && t.files() == 1 && int(t.progress) == 2);
    Target broken;
    box.cut = true;
    CHECK(!late.download(list.at(1), &broken.path, &broken.progress, &broken.cancel).isEmpty() && broken.files() == 0);
    box.cut = false;
    broken.cancel = 1;
    CHECK(late.download(list.at(1), &broken.path, &broken.progress, &broken.cancel) == "Download cancelled." && broken.files() == 0);

    CHECK(late.signOut().isEmpty() && box.revoked);
    box.access = "none";
    CHECK(!late.list(CloudEntry(), &list).isEmpty() && late.signInAgain());
}

// ---- iCloud ----

struct FakeApple : public Fake {
    bool badCookies, ended, protection;
    int refuseInit, refuseLogin; // this many times
    QByteArray zip;
    FakeApple() : badCookies(false), ended(false), protection(false), refuseInit(0), refuseLogin(0) {}

    virtual TlsHttpResult request(const char *method, const std::string &host, const std::string &path,
                                  const std::vector<std::string> &headers, const std::string &body, TlsSink sink, void *ctx)
    {
        QString all;
        for (size_t i = 0; i < headers.size(); ++i)
            all += QString::fromUtf8(headers[i].c_str()) + "\n";
        const QString full = QString::fromLatin1(path.c_str()), p = full.section('?', 0, 0);
        const QByteArray b(body.data(), int(body.size()));
        calls << QString(method) + " " + p;
        CHECK(!b.contains("secret")); // the password itself never leaves
        CHECK(all.count("Content-Type:") == 1);

        if (host == "idmsa.apple.com") {
            if (p.endsWith("/authorize/signin"))
                return answer(200, "<html></html>");
            if (p.endsWith("/signin/init") && refuseInit > 0) {
                --refuseInit;
                return answer(400, "{\"serviceErrors\":[{\"code\":\"-900007\"}]}");
            }
            if (p.endsWith("/signin/init"))
                return answer(200, "{\"iteration\":1000,\"salt\":\"" + QByteArray::fromHex(kSalt).toBase64() + "\",\"protocol\":\"s2k\",\"b\":\""
                              + QByteArray::fromHex(kB2k).toBase64() + "\",\"c\":\"c-1\"}",
                              "scnt: s1\r\nX-Apple-ID-Session-Id: id1\r\nSet-Cookie: aasp=A1; Domain=idmsa.apple.com; Path=/");
            CHECK(all.contains("scnt: s1\n") && all.contains("aasp=A1"));
            if (p.endsWith("/signin/complete"))
                return b.contains("trust-1") ? answer(200, "{}", "X-Apple-Session-Token: token-2")
                                             : answer(409, "{\"authType\":\"hsa2\"}", "X-Apple-Session-Token: token-1");
            if (p.endsWith("/verify/trusteddevice/securitycode") && QByteArray(method) == "PUT")
                return answer(202, "{}");
            if (p.endsWith("/securitycode")) {
                CHECK(p.contains("trusteddevice") || b.contains("\"phoneNumber\":{\"id\":3}"));
                return b.contains("123456") ? answer(409, "{\"securityCode\":{\"valid\":true}}")
                                            : answer(400, "{\"serviceErrors\":[{\"code\":\"-21669\",\"message\":\"x\"}]}");
            }
            if (p.endsWith("/verify/phone"))
                return answer(200, "{}");
            if (p.endsWith("/2sv/trust"))
                return answer(204, "", "X-Apple-TwoSV-Trust-Token: trust-1\r\nX-Apple-Session-Token: token-2");
            CHECK(p.endsWith("/appleauth/auth"));
            return answer(200, "{\"phoneNumberVerification\":{\"trustedPhoneNumbers\":[{\"id\":3,\"numberWithDialCode\":\"+36 00\"}]}}");
        }
        CHECK(!all.contains("aasp=")); // idmsa's cookie is not for others
        if (host == "setup.icloud.com") {
            if (p.endsWith("/requestWebAccessState"))
                return answer(200, protection ? "{\"isICDRSDisabled\":true}" : "{}");
            CHECK(p.endsWith("/accountLogin") && b.contains("token-2") && b.contains("trust-1"));
            if (refuseLogin > 0) {
                --refuseLogin;
                return answer(421, "{}");
            }
            if (ended)
                return answer(421, "{}");
            badCookies = false;
            return answer(200, "{\"dsInfo\":{\"dsid\":\"77\"},\"webservices\":{\"drivews\":{\"url\":\"https://p31-drivews.icloud.com:443\"},"
                               "\"docws\":{\"url\":\"https://p31-docws.icloud.com:443\"}}}",
                          "Set-Cookie: X-APPLE-WEBAUTH-TOKEN=\"w2\"; Domain=.icloud.com; Path=/; Secure");
        }
        if (host == "cvws.icloud-content.com") {
            CHECK(!all.contains("Cookie:") && QByteArray(method) == "GET" && b.isEmpty());
            if (p == "/moved")
                return answer(302, "", "Location: https://cvws.icloud-content.com/B/f.pdf?k=1");
            if (p == "/away")
                return answer(302, "", "Location: https://example.com/f");
            CHECK(full == "/B/f.pdf?k=1" || full == "/zip");
            return p == "/zip" ? file(zip, sink, ctx) : file(QByteArray(3000, 'a'), sink, ctx);
        }
        CHECK(all.contains("X-APPLE-WEBAUTH-TOKEN=\"w2\"") && full.contains("dsid=77") && full.contains("clientId="));
        if (protection)
            return answer(403, "{}");
        if (badCookies || ended)
            return answer(421, "{}");
        if (host == "p31-drivews.icloud.com") {
            CHECK(p == "/retrieveItemDetailsInFolders" && QByteArray(method) == "POST");
            if (b.contains("::root"))
                return answer(200, "[{\"drivewsid\":\"FOLDER::com.apple.CloudDocs::root\",\"items\":["
                    "{\"drivewsid\":\"FOLDER::com.apple.Pages::documents\",\"docwsid\":\"documents\",\"zone\":\"com.apple.Pages\",\"name\":\"Pages\",\"type\":\"APP_LIBRARY\"},"
                    "{\"drivewsid\":\"FOLDER_IN_SHARED_FOLDER::z::S\",\"docwsid\":\"S\",\"zone\":\"z\",\"name\":\"Shared\",\"type\":\"FOLDER\",\"shareID\":{\"recordName\":\"share\"}},"
                    "{\"drivewsid\":\"FILE::com.apple.CloudDocs::D1\",\"docwsid\":\"D1\",\"zone\":\"com.apple.CloudDocs\",\"name\":\"Doc\",\"extension\":\"pdf\",\"size\":3000,"
                    "\"dateModified\":\"2020-05-03T00:15:17Z\",\"type\":\"FILE\"},"
                    "{\"drivewsid\":\"FILE::com.apple.CloudDocs::E\",\"docwsid\":\"E\",\"zone\":\"com.apple.CloudDocs\",\"name\":\"empty\",\"size\":0,\"type\":\"FILE\"}]}]");
            CHECK(b == "[{\"drivewsid\":\"FOLDER_IN_SHARED_FOLDER::z::S\",\"partialData\":false,\"shareID\":{\"recordName\":\"share\"}}]");
            return answer(200, "[{\"items\":[{\"drivewsid\":\"FILE_IN_SHARED_FOLDER::z::P\",\"docwsid\":\"P\",\"zone\":\"z\",\"name\":\"Book\",\"extension\":\"pages\",\"size\":9,"
                               "\"type\":\"FILE\",\"owner\":{\"ownerRecordName\":\"_o/1\"}}]}]");
        }
        CHECK(host == "p31-docws.icloud.com" && QByteArray(method) == "GET");
        if (full.contains("document_id=P&")) {
            CHECK(p == "/ws/z/download/by_id/_o%2F1");
            return answer(200, "{\"package_token\":{\"url\":\"https://cvws.icloud-content.com/zip\"}}");
        }
        CHECK(p == "/ws/com.apple.CloudDocs/download/by_id");
        if (full.contains("document_id=X&"))
            return answer(200, "{\"data_token\":{\"url\":\"https://cvws.icloud-content.com/away\"}}");
        CHECK(full.contains("document_id=D1&"));
        return answer(200, "{\"data_token\":{\"url\":\"https://cvws.icloud-content.com/moved\"}}");
    }
};

static void testIcloud()
{
    FakeApple apple;
    AppleSession first(&apple, QVariantMap());
    CHECK(first.signIn("me@example.com", "secret") == AppleSession::NeedCode);
    CHECK(first.submitCode("000000", "secret") == AppleSession::Failed && first.error().startsWith("Wrong code."));
    AppleSession second(&apple, first.state());
    CHECK(second.sendSms() == AppleSession::NeedCode);
    CHECK(second.submitCode("123456", "secret") == AppleSession::Ok);
    CHECK(!cloudJson(second.state()).contains("secret"));
    AppleSession again(&apple, second.state()); // the phone is trusted now
    CHECK(again.signIn("me@example.com", "secret") == AppleSession::Ok);

    {   // Refused at first in several places, still one sign-in for the user.
        FakeApple moody;
        moody.refuseInit = 2;
        moody.refuseLogin = 1;
        AppleSession s(&moody, QVariantMap());
        CHECK(s.signIn("me@example.com", "secret") == AppleSession::NeedCode);
        CHECK(moody.calls.filter("/authorize/signin").size() == 1);
        CHECK(s.newCode() == AppleSession::NeedCode && s.error().isEmpty());
        CHECK(s.submitCode("123456", "secret") == AppleSession::Ok);
        CHECK(moody.calls.filter("/trusteddevice/securitycode").size() == 3); // asked twice, sent once
        CHECK(!s.trace().join(",").contains("example.com") && s.trace().contains("/signin/init 400 (-900007)"));
        moody.refuseLogin = 100; // the code is not checked a second time
        AppleSession t(&moody, QVariantMap());
        CHECK(t.signIn("me@example.com", "secret") == AppleSession::NeedCode);
        CHECK(t.submitCode("123456", "secret") != AppleSession::Ok);
    }

    bb::data::JsonDataAccess json;
    const QVariantMap state = json.loadFromBuffer(cloudJson(second.state())).toMap();
    IcloudDrive drive(&apple, state);
    QList<CloudEntry> list;
    apple.badCookies = true; // renewed without asking the user
    CHECK(drive.list(CloudEntry(), &list).isEmpty() && list.size() == 4);
    CHECK(list.at(0).folder && list.at(0).name == "Pages" && list.at(1).folder && !list.at(2).folder);
    CHECK(list.at(2).name == "Doc.pdf" && list.at(2).size == 3000);
    CHECK(list.at(2).time == QDateTime(QDate(2020, 5, 3), QTime(0, 15, 17), Qt::UTC));
    QList<CloudEntry> shared;
    CHECK(drive.list(list.at(1), &shared).isEmpty() && shared.size() == 1 && shared.at(0).name == "Book.pages");

    Target pdf, empty, book, away;
    CHECK(drive.download(list.at(2), &pdf.path, &pdf.progress, &pdf.cancel).isEmpty() && content(pdf.path) == QByteArray(3000, 'a'));
    CHECK(drive.download(list.at(3), &empty.path, &empty.progress, &empty.cancel).isEmpty() && content(empty.path).isEmpty());
    apple.zip = "PK\x03\x04 and more than nine bytes";
    CHECK(drive.download(shared.at(0), &book.path, &book.progress, &book.cancel).isEmpty());
    CHECK(book.path.endsWith("x.bin.zip") && content(book.path) == apple.zip && book.files() == 1);
    CloudEntry elsewhere = list.at(2); // never to a server that is not Apple's
    elsewhere.more.insert("docwsid", "X");
    CHECK(drive.download(elsewhere, &away.path, &away.progress, &away.cancel).contains("unexpected server") && away.files() == 0);

    apple.protection = true;
    CHECK(drive.list(CloudEntry(), &list).contains("Advanced Data Protection") && !drive.signInAgain());
    apple.protection = false;
    apple.ended = true;
    CHECK(drive.list(CloudEntry(), &list).contains("Sign in again") && drive.signInAgain());
}

int main()
{
    CHECK(psa_crypto_init() == PSA_SUCCESS);
    testSrp();
    testJson();
    testChunks();
    testDropbox();
    testIcloud();
    return result("clouds");
}
