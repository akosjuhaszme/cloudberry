// SPDX-License-Identifier: MIT
// Minimal blocking HTTPS client over a bundled Mbed TLS (TLS 1.2 + 1.3).
// BB10's system OpenSSL/Qt 4 stack cannot handshake with many current servers,
// so CloudBerry uses this instead of QNetworkAccessManager. Plain C++, no Qt, no exceptions.
// From SyncBerry/FitBerry (akosjuhaszme/fitberry, app/src/TlsHttp.*), plus a streaming sink.
#ifndef TLSHTTP_H
#define TLSHTTP_H

#include <string>
#include <vector>

// Receives a streamed response body; return false to cancel.
typedef bool (*TlsSink)(const char *data, size_t len, void *ctx);

struct TlsHttpResult {
    int status;            // HTTP status, 0 if no response
    std::string body;      // decoded body (chunked handled)
    std::string error;     // empty on success
    std::string tlsInfo;   // e.g. "TLSv1.3 TLS1-3-AES-128-GCM-SHA256"
    std::string headers;   // raw header block (status line + header lines, CRLF separated)
    bool sized;            // streamed body: the server told where it ends
    bool truncated;        // streamed body: it ended before that
    TlsHttpResult() : status(0), sized(false), truncated(false) {}
};

// Call once from the main thread before any request.
bool tlsHttpGlobalInit();

// Blocking; call it from a worker thread. Calls are serialised internally.
// method: "GET", "POST", "DELETE", ...
// headers: full lines without CRLF, e.g. "x-api-key: abc". Content-Length is added for a body.
// host: "example.com" or "example.com:8443" or "203.0.113.5:9443" (where to connect).
// tlsName: optional name for SNI, certificate verification and the Host header
//          (e.g. a name while connecting to an IP); empty = the host itself.
// extraCaFile: optional PEM CA(s) trusted in addition to caFile (private server CA); empty = none.
// certFile/keyFile: optional PEM client certificate + unencrypted PEM key (mTLS); empty = none.
TlsHttpResult tlsHttpRequest(const std::string &method, const std::string &host,
                             const std::string &tlsName,
                             const std::string &path, const std::vector<std::string> &headers,
                             const std::string &body, const std::string &caFile,
                             const std::string &extraCaFile,
                             const std::string &certFile, const std::string &keyFile, int timeoutMs,
                             TlsSink sink = 0, void *sinkCtx = 0);

// Checks one PEM file without connecting (for an on-screen status).
// isKey=false: certificate(s), returns "" and fills *info with "N cert(s), first: <subject>".
// isKey=true: private key (unencrypted). Returns an error text, or "" when it parses.
std::string tlsHttpCheckPem(const std::string &file, bool isKey, std::string *info);

#endif
