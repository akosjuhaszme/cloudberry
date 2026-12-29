// SPDX-License-Identifier: MIT
#include "TlsHttp.h"
#include "ChunkDecoder.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

namespace {

const int kConnectTimeout = 15000; // ms
const int kSendTimeout = 30; // s

std::string mbedErr(const char *what, int code)
{
    char buf[160];
    mbedtls_strerror(code, buf, sizeof buf);
    char out[256];
    snprintf(out, sizeof out, "%s: -0x%04X %s", what, (unsigned)(-code), buf);
    return out;
}

std::string verifyErr(unsigned flags)
{
    char buf[512];
    mbedtls_x509_crt_verify_info(buf, sizeof buf, "", flags);
    std::string s(buf);
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '\n')
            s[i] = ';';
    return "certificate: " + s;
}

bool iequalsPrefix(const std::string &line, const char *prefix)
{
    const size_t n = strlen(prefix);
    if (line.size() < n)
        return false;
    for (size_t i = 0; i < n; ++i) {
        char a = line[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = char(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = char(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

// True once raw holds a whole HTTP answer (Content-Length reached or the last
// chunk seen). Needed because some servers (MEGA's API) keep the connection
// open despite "Connection: close", so waiting for EOF would time out.
// bodyLen < 0 means: no Content-Length header.
static bool headerInfo(const std::string &raw, size_t *hdrEnd, long long *bodyLen, bool *chunked)
{
    const size_t end = raw.find("\r\n\r\n");
    if (end == std::string::npos)
        return false;
    *hdrEnd = end + 4;
    *bodyLen = -1;
    *chunked = false;
    size_t pos = raw.find("\r\n");
    while (pos != std::string::npos && pos < end) {
        const size_t next = raw.find("\r\n", pos + 2);
        const std::string line = raw.substr(pos + 2, (next == std::string::npos ? end : next) - pos - 2);
        if (iequalsPrefix(line, "content-length:"))
            *bodyLen = atoll(line.c_str() + 15);
        else if (iequalsPrefix(line, "transfer-encoding:") && line.find("chunked") != std::string::npos)
            *chunked = true;
        pos = next;
    }
    return true;
}

static bool responseComplete(const std::string &raw)
{
    size_t hdrEnd = 0;
    long long bodyLen = -1;
    bool chunked = false;
    if (!headerInfo(raw, &hdrEnd, &bodyLen, &chunked))
        return false;
    if (chunked)
        return raw.size() >= hdrEnd + 5 && raw.compare(raw.size() - 5, 5, "0\r\n\r\n") == 0
            && (raw.size() == hdrEnd + 5 || raw.compare(raw.size() - 7, 2, "\r\n") == 0);
    if (bodyLen >= 0)
        return (long long)(raw.size() - hdrEnd) >= bodyLen;
    return false;
}

// Splits raw response into status + body; decodes chunked transfer encoding.
bool parseResponse(const std::string &raw, TlsHttpResult *r)
{
    const size_t hdrEnd = raw.find("\r\n\r\n");
    if (hdrEnd == std::string::npos) {
        r->error = "incomplete HTTP answer";
        return false;
    }
    const std::string head = raw.substr(0, hdrEnd);
    std::string body = raw.substr(hdrEnd + 4);
    const size_t sp = head.find(' ');
    if (head.compare(0, 5, "HTTP/") != 0 || sp == std::string::npos) {
        r->error = "not an HTTP answer";
        return false;
    }
    r->status = atoi(head.c_str() + sp + 1);
    r->headers = head;

    bool chunked = false;
    size_t pos = head.find("\r\n");
    while (pos != std::string::npos) {
        const size_t next = head.find("\r\n", pos + 2);
        const std::string line = head.substr(pos + 2, next == std::string::npos ? std::string::npos : next - pos - 2);
        if (iequalsPrefix(line, "transfer-encoding:") && line.find("chunked") != std::string::npos)
            chunked = true;
        pos = next;
    }
    if (!chunked) {
        size_t he = 0;
        long long bodyLen = -1;
        bool ch = false;
        if (headerInfo(raw, &he, &bodyLen, &ch) && bodyLen >= 0 && (long long)body.size() < bodyLen) {
            r->error = "truncated answer";
            return false;
        }
        r->body = body;
        return true;
    }
    std::string out;
    size_t p = 0;
    for (;;) {
        const size_t eol = body.find("\r\n", p);
        if (eol == std::string::npos) { // the closing "0" chunk never came
            r->error = "truncated chunked answer";
            return false;
        }
        const unsigned long len = strtoul(body.c_str() + p, 0, 16);
        p = eol + 2;
        if (len == 0)
            break;
        if (len > body.size() - p) {
            r->error = "truncated chunked answer";
            return false;
        }
        out.append(body, p, len);
        p += len + 2;
    }
    r->body = out;
    return true;
}

// mbedtls_net_connect() waits as long as the system likes, which can be minutes
// while the phone has no proper network.
int connectWithin(mbedtls_net_context *net, const char *host, const char *port, int timeoutMs)
{
    signal(SIGPIPE, SIG_IGN); // as mbedtls_net_connect() does
    struct addrinfo hints, *list = 0;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    if (getaddrinfo(host, port, &hints, &list) != 0)
        return MBEDTLS_ERR_NET_UNKNOWN_HOST;
    int ret = MBEDTLS_ERR_NET_UNKNOWN_HOST;
    for (struct addrinfo *a = list; a && timeoutMs > 0; a = a->ai_next) {
        // Leave half of the time for the next address (IPv6 without a route, for example).
        const int wait = a->ai_next ? timeoutMs / 2 : timeoutMs;
        net->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (net->fd < 0) {
            ret = MBEDTLS_ERR_NET_SOCKET_FAILED;
            continue;
        }
        ret = MBEDTLS_ERR_NET_CONNECT_FAILED;
        if (mbedtls_net_set_nonblock(net) == 0) {
            bool connected = connect(net->fd, a->ai_addr, a->ai_addrlen) == 0;
            if (!connected && errno == EINPROGRESS) {
                int error = 0;
                socklen_t size = sizeof error;
                const int ready = mbedtls_net_poll(net, MBEDTLS_NET_POLL_WRITE, uint32_t(wait));
                if (ready == 0)
                    ret = MBEDTLS_ERR_SSL_TIMEOUT;
                connected = ready > 0 && getsockopt(net->fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0;
            }
            if (connected && mbedtls_net_set_block(net) == 0) {
                struct timeval tv; // a dead connection must not block a write for ever
                tv.tv_sec = kSendTimeout;
                tv.tv_usec = 0;
                setsockopt(net->fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&tv), sizeof tv);
                ret = 0;
                break;
            }
        }
        close(net->fd);
        net->fd = -1;
        if (ret == MBEDTLS_ERR_SSL_TIMEOUT)
            timeoutMs -= wait;
    }
    freeaddrinfo(list);
    return ret;
}

// A fatal alert from the server during/just after the handshake usually means it
// wants a (valid) client certificate. TLS 1.3 servers send it after our Finished,
// so it can also show up on the first read.
std::string alertErr(const char *what, int code, bool haveCert)
{
    if (code != MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE)
        return mbedErr(what, code);
    return haveCert ? "the server refused the client certificate (" + mbedErr(what, code) + ")"
                    : "the server refused the connection (" + mbedErr(what, code) + ")";
}

// Mbed TLS is built without MBEDTLS_THREADING_C, so requests are serialised.
pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

} // namespace

std::string tlsHttpCheckPem(const std::string &file, bool isKey, std::string *info)
{
    pthread_mutex_lock(&g_lock);
    std::string err;
    if (isKey) {
        mbedtls_pk_context pk;
        mbedtls_entropy_context entropy;
        mbedtls_ctr_drbg_context drbg;
        mbedtls_pk_init(&pk);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        int ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                        (const unsigned char *)"cloudberry", 8);
        if (ret == 0)
            ret = mbedtls_pk_parse_keyfile(&pk, file.c_str(), 0, mbedtls_ctr_drbg_random, &drbg);
        if (ret != 0)
            err = mbedErr("cannot read the key (must be unencrypted PEM)", ret);
        else if (info)
            *info = mbedtls_pk_get_name(&pk);
        mbedtls_pk_free(&pk);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    } else {
        mbedtls_x509_crt crt;
        mbedtls_x509_crt_init(&crt);
        const int ret = mbedtls_x509_crt_parse_file(&crt, file.c_str());
        if (ret < 0) {
            err = mbedErr("cannot read the certificate (must be PEM)", ret);
        } else if (ret > 0 && crt.raw.len == 0) {
            err = "no usable certificate in the file";
        } else if (info) {
            int n = 0;
            for (const mbedtls_x509_crt *c = &crt; c && c->raw.len; c = c->next)
                ++n;
            char subj[256];
            if (mbedtls_x509_dn_gets(subj, sizeof subj, &crt.subject) < 0)
                subj[0] = 0;
            char num[16];
            snprintf(num, sizeof num, "%d", n);
            *info = std::string(num) + (n == 1 ? " certificate, " : " certificates, ") + subj;
            if (ret > 0)
                *info += " (some entries skipped)";
        }
        mbedtls_x509_crt_free(&crt);
    }
    pthread_mutex_unlock(&g_lock);
    return err;
}

bool tlsHttpGlobalInit()
{
    return psa_crypto_init() == PSA_SUCCESS;
}

TlsHttpResult tlsHttpRequest(const std::string &method, const std::string &host,
                             const std::string &tlsName,
                             const std::string &path, const std::vector<std::string> &headers,
                             const std::string &body, const std::string &caFile,
                             const std::string &extraCaFile,
                             const std::string &certFile, const std::string &keyFile, int timeoutMs,
                             TlsSink sink, void *sinkCtx)
{
    pthread_mutex_lock(&g_lock);
    bool streaming = false;   // sink set and the 200 header has been seen
    bool headerDone = false;
    long long streamLeft = -1; // bytes of streamed body still expected (-1: unknown)
    bool chunkedStream = false;
    ChunkDecoder chunks;
    std::string plain;
    TlsHttpResult r;
    mbedtls_net_context net;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt ca;
    mbedtls_x509_crt own;
    mbedtls_pk_context ownKey;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_net_init(&net);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_x509_crt_init(&own);
    mbedtls_pk_init(&ownKey);
    const bool haveCert = !certFile.empty() && !keyFile.empty();
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);

    // "host" or "host:port"
    std::string name = host, port = "443";
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        name = host.substr(0, colon);
        port = host.substr(colon + 1);
    }
    int ret = 0;
    std::string raw;
    const char *pers = "cloudberry";
    do {
        ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                    (const unsigned char *)pers, strlen(pers));
        if (ret != 0) { r.error = mbedErr("rng", ret); break; }
        ret = mbedtls_x509_crt_parse_file(&ca, caFile.c_str());
        if (ret < 0) { r.error = mbedErr("CA file", ret); break; }
        if (!extraCaFile.empty()) {
            // Own CA of a private server: added to the bundled roots; chain and
            // hostname/IP checks stay on (VERIFY_REQUIRED + set_hostname below).
            ret = mbedtls_x509_crt_parse_file(&ca, extraCaFile.c_str());
            if (ret != 0) { r.error = mbedErr("extra CA file", ret); break; }
        }
        ret = connectWithin(&net, name.c_str(), port.c_str(), timeoutMs > 0 && timeoutMs < kConnectTimeout ? timeoutMs : kConnectTimeout);
        if (ret != 0) { r.error = mbedErr("connect", ret); break; }
        ret = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                          MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        if (ret != 0) { r.error = mbedErr("config", ret); break; }
        mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&conf, &ca, 0);
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
        mbedtls_ssl_conf_read_timeout(&conf, (uint32_t)timeoutMs);
        if (haveCert) {
            // Never log or copy the key; only the error code is reported.
            ret = mbedtls_x509_crt_parse_file(&own, certFile.c_str());
            if (ret != 0) { r.error = mbedErr("client certificate", ret); break; }
            ret = mbedtls_pk_parse_keyfile(&ownKey, keyFile.c_str(), 0, mbedtls_ctr_drbg_random, &drbg);
            if (ret != 0) { r.error = mbedErr("client key (must be unencrypted PEM)", ret); break; }
            ret = mbedtls_ssl_conf_own_cert(&conf, &own, &ownKey);
            if (ret != 0) { r.error = mbedErr("client certificate", ret); break; }
        }
        ret = mbedtls_ssl_setup(&ssl, &conf);
        if (ret != 0) { r.error = mbedErr("setup", ret); break; }
        // SNI + certificate name check (DNS name or IP SAN).
        ret = mbedtls_ssl_set_hostname(&ssl, tlsName.empty() ? name.c_str() : tlsName.c_str());
        if (ret != 0) { r.error = mbedErr("hostname", ret); break; }
        mbedtls_ssl_set_bio(&ssl, &net, mbedtls_net_send, 0, mbedtls_net_recv_timeout);

        while ((ret = mbedtls_ssl_handshake(&ssl)) != 0) {
            if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE)
                break;
        }
        if (ret != 0) {
            const unsigned flags = mbedtls_ssl_get_verify_result(&ssl);
            r.error = (ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags)
                          ? verifyErr(flags) : alertErr("TLS handshake", ret, haveCert);
            break;
        }
        r.tlsInfo = std::string(mbedtls_ssl_get_version(&ssl)) + " " + mbedtls_ssl_get_ciphersuite(&ssl);

        const std::string hostHeader = tlsName.empty() ? host
            : (colon == std::string::npos ? tlsName : tlsName + host.substr(colon));
        std::string req = method + " " + path + " HTTP/1.1\r\nHost: " + hostHeader + "\r\n";
        for (size_t i = 0; i < headers.size(); ++i)
            req += headers[i] + "\r\n";
        if (!body.empty() || method == "POST" || method == "PUT") {
            char len[32];
            snprintf(len, sizeof len, "%lu", (unsigned long)body.size());
            req += std::string("Content-Length: ") + len + "\r\n";
        }
        req += "Connection: close\r\n\r\n";
        req += body;
        size_t sent = 0;
        while (sent < req.size()) {
            ret = mbedtls_ssl_write(&ssl, (const unsigned char *)req.data() + sent, req.size() - sent);
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
            if (ret < 0)
                break;
            sent += size_t(ret);
        }
        if (ret < 0) { r.error = mbedErr("send", ret); break; }

        unsigned char buf[4096];
        for (;;) {
            ret = mbedtls_ssl_read(&ssl, buf, sizeof buf);
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
#if defined(MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            if (ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
                continue;
#endif
            if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == 0)
                break;
            if (ret < 0) {
                // Some servers just drop the TCP connection after the body.
                // (A streaming caller checks the byte count itself.)
                if ((raw.empty() && !streaming) || ret != MBEDTLS_ERR_NET_CONN_RESET)
                    r.error = raw.empty() ? alertErr("read", ret, haveCert) : mbedErr("read", ret);
                break;
            }
            if (streaming && chunkedStream) {
                plain.clear();
                const bool good = chunks.feed((const char *)buf, size_t(ret), &plain);
                if (!plain.empty() && !sink(plain.data(), plain.size(), sinkCtx)) { r.error = "cancelled"; break; }
                if (!good) { r.error = "damaged chunked answer"; break; }
                if (chunks.done())
                    break;
                continue;
            }
            if (streaming) {
                if (!sink((const char *)buf, size_t(ret), sinkCtx)) { r.error = "cancelled"; break; }
                if (streamLeft >= 0) {
                    streamLeft -= ret;
                    if (streamLeft <= 0)
                        break;
                }
                continue;
            }
            raw.append((const char *)buf, size_t(ret));
            if (sink && !headerDone) {
                const size_t hdrEnd = raw.find("\r\n\r\n");
                if (hdrEnd != std::string::npos) {
                    headerDone = true;
                    const size_t sp = raw.find(' ');
                    r.status = (sp != std::string::npos && sp < hdrEnd) ? atoi(raw.c_str() + sp + 1) : 0;
                    if (r.status == 200) {
                        // Body goes straight to the sink.
                        streaming = true;
                        size_t he = 0;
                        long long bl = -1;
                        bool ch = false;
                        if (headerInfo(raw, &he, &bl, &ch) && !ch)
                            streamLeft = bl;
                        chunkedStream = ch;
                        r.sized = ch || bl >= 0;
                        r.headers = raw.substr(0, hdrEnd);
                        std::string rest = raw.substr(hdrEnd + 4);
                        raw.clear();
                        if (ch) {
                            plain.clear();
                            if (!chunks.feed(rest.data(), rest.size(), &plain)) {
                                r.error = "damaged chunked answer";
                                break;
                            }
                            rest = plain;
                        }
                        if (!rest.empty() && !sink(rest.data(), rest.size(), sinkCtx)) {
                            r.error = "cancelled";
                            break;
                        }
                        if (streamLeft >= 0) {
                            streamLeft -= (long long)rest.size();
                            if (streamLeft <= 0)
                                break;
                        }
                        if (ch && chunks.done())
                            break;
                        continue;
                    }
                }
            }
            if (!streaming && (!sink || headerDone) && responseComplete(raw))
                break;
            if (raw.size() > 16u * 1024u * 1024u) { r.error = "answer too large"; break; }
        }
        mbedtls_ssl_close_notify(&ssl);
    } while (0);

    if (r.error.empty() && !streaming)
        parseResponse(raw, &r);
    r.truncated = streaming && (chunkedStream ? !chunks.done() : streamLeft > 0);

    mbedtls_net_free(&net);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca);
    mbedtls_x509_crt_free(&own);
    mbedtls_pk_free(&ownKey);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
    pthread_mutex_unlock(&g_lock);
    return r;
}
