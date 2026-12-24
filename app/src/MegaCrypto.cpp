// SPDX-License-Identifier: MIT
#include "MegaCrypto.h"

#include <mbedtls/bignum.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <pthread.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>

static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

std::string b64urlDecode(const std::string &in)
{
    std::string out;
    unsigned int acc = 0;
    int bits = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        char c = in[i];
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '-' || c == '+') v = 62;
        else if (c == '_' || c == '/') v = 63;
        else continue; // '=' padding, whitespace
        acc = (acc << 6) | unsigned(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += char((acc >> bits) & 0xff);
        }
    }
    return out;
}

std::string b64urlEncode(const std::string &in)
{
    std::string out;
    unsigned int acc = 0;
    int bits = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        acc = (acc << 8) | (unsigned char)in[i];
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out += kB64[(acc >> bits) & 0x3f];
        }
    }
    if (bits > 0)
        out += kB64[(acc << (6 - bits)) & 0x3f];
    return out;
}

static std::string aesEcb(const std::string &key, const std::string &data, bool enc)
{
    std::string out(data.size(), '\0');
    if (key.size() != 16 || data.size() % 16)
        return std::string();
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    if (enc)
        mbedtls_aes_setkey_enc(&aes, (const unsigned char *)key.data(), 128);
    else
        mbedtls_aes_setkey_dec(&aes, (const unsigned char *)key.data(), 128);
    for (size_t i = 0; i < data.size(); i += 16)
        mbedtls_aes_crypt_ecb(&aes, enc ? MBEDTLS_AES_ENCRYPT : MBEDTLS_AES_DECRYPT,
                              (const unsigned char *)data.data() + i, (unsigned char *)&out[i]);
    mbedtls_aes_free(&aes);
    return out;
}

std::string aesEcbEncrypt(const std::string &key, const std::string &data) { return aesEcb(key, data, true); }
std::string aesEcbDecrypt(const std::string &key, const std::string &data) { return aesEcb(key, data, false); }

std::string aesCbcDecryptZeroIv(const std::string &key, const std::string &data)
{
    if (key.size() != 16 || data.empty() || data.size() % 16)
        return std::string();
    std::string out(data.size(), '\0');
    unsigned char iv[16];
    memset(iv, 0, sizeof iv);
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_dec(&aes, (const unsigned char *)key.data(), 128);
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, data.size(), iv,
                          (const unsigned char *)data.data(), (unsigned char *)&out[0]);
    mbedtls_aes_free(&aes);
    return out;
}

std::string megaPrepareKeyV1(const std::string &passwordUtf8)
{
    static const unsigned char init[16] = { 0x93, 0xC4, 0x67, 0xE3, 0x7D, 0xB0, 0xC7, 0xA4,
                                            0xD1, 0xBE, 0x3F, 0x81, 0x01, 0x52, 0xCB, 0x56 };
    std::string pw = passwordUtf8;
    while (pw.size() % 16)
        pw += '\0';
    if (pw.empty())
        pw.assign(16, '\0');
    const size_t chunks = pw.size() / 16;
    mbedtls_aes_context *aes = new mbedtls_aes_context[chunks];
    for (size_t c = 0; c < chunks; ++c) {
        mbedtls_aes_init(&aes[c]);
        mbedtls_aes_setkey_enc(&aes[c], (const unsigned char *)pw.data() + c * 16, 128);
    }
    unsigned char k[16];
    memcpy(k, init, 16);
    for (int r = 0; r < 0x10000; ++r)
        for (size_t c = 0; c < chunks; ++c)
            mbedtls_aes_crypt_ecb(&aes[c], MBEDTLS_AES_ENCRYPT, k, k);
    for (size_t c = 0; c < chunks; ++c)
        mbedtls_aes_free(&aes[c]);
    delete[] aes;
    return std::string((const char *)k, 16);
}

std::string megaUserHashV1(const std::string &emailLower, const std::string &passwordKey)
{
    unsigned char h[16];
    memset(h, 0, sizeof h);
    std::string s = emailLower;
    while (s.size() % 4)
        s += '\0';
    for (size_t w = 0; w < s.size() / 4; ++w)
        for (int b = 0; b < 4; ++b)
            h[(w % 4) * 4 + b] ^= (unsigned char)s[w * 4 + b];
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, (const unsigned char *)passwordKey.data(), 128);
    for (int r = 0; r < 0x4000; ++r)
        mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, h, h);
    mbedtls_aes_free(&aes);
    std::string out((const char *)h, 4);
    out.append((const char *)h + 8, 4);
    return b64urlEncode(out);
}

std::string megaDeriveV2(const std::string &passwordUtf8, const std::string &salt)
{
    unsigned char out[32];
    const int ret = mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA512,
                                                  (const unsigned char *)passwordUtf8.data(), passwordUtf8.size(),
                                                  (const unsigned char *)salt.data(), salt.size(),
                                                  100000, sizeof out, out);
    if (ret != 0)
        return std::string();
    return std::string((const char *)out, sizeof out);
}

// Reads one MPI (2-byte big-endian bit count + bytes) at *pos.
static bool readMpi(const std::string &buf, size_t *pos, mbedtls_mpi *x)
{
    if (*pos + 2 > buf.size())
        return false;
    const size_t bitsLen = ((unsigned char)buf[*pos] << 8) | (unsigned char)buf[*pos + 1];
    const size_t len = (bitsLen + 7) / 8;
    *pos += 2;
    if (*pos + len > buf.size())
        return false;
    if (mbedtls_mpi_read_binary(x, (const unsigned char *)buf.data() + *pos, len) != 0)
        return false;
    *pos += len;
    return true;
}

bool megaDecryptSid(const std::string &privkPlain, const std::string &csidB64, std::string *sidB64)
{
    mbedtls_mpi p, q, d, u, n, c, m;
    mbedtls_mpi_init(&p); mbedtls_mpi_init(&q); mbedtls_mpi_init(&d); mbedtls_mpi_init(&u);
    mbedtls_mpi_init(&n); mbedtls_mpi_init(&c); mbedtls_mpi_init(&m);
    bool ok = false;
    size_t pos = 0;
    const std::string csid = b64urlDecode(csidB64);
    size_t cpos = 0;
    do {
        if (!readMpi(privkPlain, &pos, &p) || !readMpi(privkPlain, &pos, &q)
            || !readMpi(privkPlain, &pos, &d) || !readMpi(privkPlain, &pos, &u))
            break;
        if (!readMpi(csid, &cpos, &c))
            break;
        if (mbedtls_mpi_mul_mpi(&n, &p, &q) != 0)
            break;
        if (mbedtls_mpi_exp_mod(&m, &c, &d, &n, 0) != 0)
            break;
        const size_t len = mbedtls_mpi_size(&m);
        std::string bytes(len, '\0');
        if (len == 0 || mbedtls_mpi_write_binary(&m, (unsigned char *)&bytes[0], len) != 0)
            break;
        if (bytes.size() < 43)
            break;
        *sidB64 = b64urlEncode(bytes.substr(0, 43));
        ok = true;
    } while (0);
    mbedtls_mpi_free(&p); mbedtls_mpi_free(&q); mbedtls_mpi_free(&d); mbedtls_mpi_free(&u);
    mbedtls_mpi_free(&n); mbedtls_mpi_free(&c); mbedtls_mpi_free(&m);
    return ok;
}

bool megaNodeKey(const std::string &encKey, const std::string &masterKey, bool isFile,
                 std::string *aesKey, std::string *iv8)
{
    if (encKey.size() != (isFile ? 32u : 16u))
        return false;
    const std::string k = aesEcbDecrypt(masterKey, encKey);
    if (k.empty())
        return false;
    if (!isFile) {
        *aesKey = k;
        iv8->clear();
        return true;
    }
    std::string a(16, '\0');
    for (int i = 0; i < 16; ++i)
        a[i] = char(k[i] ^ k[16 + i]);
    *aesKey = a;
    *iv8 = k.substr(16, 8);
    return true;
}

std::string megaDecryptAttr(const std::string &attrB64, const std::string &aesKey)
{
    std::string plain = aesCbcDecryptZeroIv(aesKey, b64urlDecode(attrB64));
    if (plain.compare(0, 5, "MEGA{") != 0)
        return std::string();
    size_t end = plain.size();
    while (end > 0 && plain[end - 1] == '\0')
        --end;
    return plain.substr(4, end - 4);
}

MegaCtr::MegaCtr(const std::string &aesKey, const std::string &iv8)
    : m_off(0)
{
    mbedtls_aes_init(&m_aes);
    mbedtls_aes_setkey_enc(&m_aes, (const unsigned char *)aesKey.data(), 128);
    memset(m_nonce, 0, sizeof m_nonce);
    memcpy(m_nonce, iv8.data(), iv8.size() < 8 ? iv8.size() : 8);
    memset(m_stream, 0, sizeof m_stream);
}

MegaCtr::~MegaCtr()
{
    mbedtls_aes_free(&m_aes);
}

void MegaCtr::process(const char *in, size_t len, char *out)
{
    mbedtls_aes_crypt_ctr(&m_aes, len, &m_off, m_nonce, m_stream,
                          (const unsigned char *)in, (unsigned char *)out);
}

// ---- Hashcash (see MegaCrypto.h; algorithm as in MEGA's open-source SDK) ----

namespace {
const size_t kHcToken = 48;
const size_t kHcRepeat = 262144;

struct HcShared {
    const unsigned char *area;   // 4 nonce bytes + token * kHcRepeat
    size_t areaSize;
    uint32_t threshold;
    volatile int stop;
    volatile int found;
    uint32_t nonce;
    time_t deadline;
    volatile int *tries;
    pthread_mutex_t mx;
};

struct HcWorker {
    HcShared *sh;
    uint32_t start, stride;
};

void *hcRun(void *arg)
{
    HcWorker *w = static_cast<HcWorker *>(arg);
    HcShared *sh = w->sh;
    unsigned char block[64];
    memcpy(block + 4, sh->area + 4, 60);
    unsigned char digest[32];
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    for (uint32_t n = w->start; !sh->stop; n += w->stride) {
        block[0] = (unsigned char)(n >> 24);
        block[1] = (unsigned char)(n >> 16);
        block[2] = (unsigned char)(n >> 8);
        block[3] = (unsigned char)n;
        mbedtls_sha256_starts(&ctx, 0);
        mbedtls_sha256_update(&ctx, block, 64);
        mbedtls_sha256_update(&ctx, sh->area + 64, sh->areaSize - 64);
        mbedtls_sha256_finish(&ctx, digest);
        const uint32_t first = (uint32_t(digest[0]) << 24) | (uint32_t(digest[1]) << 16)
                             | (uint32_t(digest[2]) << 8) | uint32_t(digest[3]);
        pthread_mutex_lock(&sh->mx);
        if (sh->tries)
            ++*sh->tries;
        if (first <= sh->threshold && !sh->found) {
            sh->found = 1;
            sh->nonce = n;
            sh->stop = 1;
        }
        if (time(0) > sh->deadline)
            sh->stop = 1;
        pthread_mutex_unlock(&sh->mx);
    }
    mbedtls_sha256_free(&ctx);
    return 0;
}
} // namespace

std::string megaHashcash(const std::string &tokenB64, int easiness, int maxSeconds, volatile int *tries)
{
    const std::string token = b64urlDecode(tokenB64);
    if (token.size() != kHcToken || easiness < 0 || easiness > 255)
        return std::string();
    const size_t areaSize = 4 + kHcRepeat * kHcToken;
    unsigned char *area = static_cast<unsigned char *>(malloc(areaSize));
    if (!area)
        return std::string();
    memset(area, 0, 4);
    for (size_t i = 0; i < kHcRepeat; ++i)
        memcpy(area + 4 + i * kHcToken, token.data(), kHcToken);

    HcShared sh;
    sh.area = area;
    sh.areaSize = areaSize;
    sh.threshold = uint32_t((((easiness & 63) << 1) + 1)) << ((easiness >> 6) * 7 + 3);
    sh.stop = 0;
    sh.found = 0;
    sh.nonce = 0;
    sh.deadline = time(0) + maxSeconds;
    sh.tries = tries;
    pthread_mutex_init(&sh.mx, 0);

    const int kWorkers = 4; // the Passport has four cores
    HcWorker workers[kWorkers];
    pthread_t threads[kWorkers];
    int started = 0;
    for (int i = 0; i < kWorkers; ++i) {
        workers[i].sh = &sh;
        workers[i].start = uint32_t(i);
        workers[i].stride = uint32_t(kWorkers);
        if (pthread_create(&threads[i], 0, hcRun, &workers[i]) == 0)
            ++started;
        else
            break;
    }
    if (started == 0)
        hcRun(&workers[0]);
    for (int i = 0; i < started; ++i)
        pthread_join(threads[i], 0);
    pthread_mutex_destroy(&sh.mx);
    free(area);
    if (!sh.found)
        return std::string();
    std::string nonce(4, '\0');
    nonce[0] = char(sh.nonce >> 24);
    nonce[1] = char(sh.nonce >> 16);
    nonce[2] = char(sh.nonce >> 8);
    nonce[3] = char(sh.nonce);
    return b64urlEncode(nonce);
}

// ---- Upload helpers ----

MegaMac::MegaMac(const std::string &aesKey, const std::string &nonce8)
{
    mbedtls_aes_init(&m_aes);
    mbedtls_aes_setkey_enc(&m_aes, (const unsigned char *)aesKey.data(), 128);
    memcpy(m_nonce, nonce8.data(), 8);
    memset(m_file, 0, 16);
}

MegaMac::~MegaMac()
{
    mbedtls_aes_free(&m_aes);
}

void MegaMac::addChunk(const char *data, size_t len)
{
    unsigned char mac[16];
    memcpy(mac, m_nonce, 8);
    memcpy(mac + 8, m_nonce, 8);
    for (size_t off = 0; off < len; off += 16) {
        const size_t n = len - off < 16 ? len - off : 16;
        for (size_t i = 0; i < n; ++i)
            mac[i] ^= (unsigned char)data[off + i];
        mbedtls_aes_crypt_ecb(&m_aes, MBEDTLS_AES_ENCRYPT, mac, mac);
    }
    for (int i = 0; i < 16; ++i)
        m_file[i] ^= mac[i];
    mbedtls_aes_crypt_ecb(&m_aes, MBEDTLS_AES_ENCRYPT, m_file, m_file);
}

std::string MegaMac::metaMac()
{
    std::string out(8, '\0');
    for (int i = 0; i < 4; ++i) {
        out[i] = char(m_file[i] ^ m_file[4 + i]);
        out[4 + i] = char(m_file[8 + i] ^ m_file[12 + i]);
    }
    return out;
}

long long megaChunkEnd(long long start, long long size)
{
    const long long seg = 131072;
    long long cp = 0;
    for (int i = 1; i <= 8; ++i) {
        const long long np = cp + i * seg;
        if (start >= cp && start < np)
            return np < size ? np : size;
        cp = np;
    }
    const long long end = start + 8 * seg;
    return end < size ? end : size;
}

std::string megaRandom(size_t n)
{
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    std::string out(n, '\0');
    const char *pers = "cloudberry-upload";
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)pers, strlen(pers)) != 0
        || mbedtls_ctr_drbg_random(&drbg, (unsigned char *)&out[0], n) != 0)
        out.clear();
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
    return out;
}

std::string megaEncryptAttr(const std::string &json, const std::string &aesKey)
{
    std::string plain = "MEGA" + json;
    while (plain.size() % 16)
        plain += '\0';
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, (const unsigned char *)aesKey.data(), 128);
    unsigned char iv[16];
    memset(iv, 0, sizeof iv);
    std::string out(plain.size(), '\0');
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, plain.size(), iv,
                          (const unsigned char *)plain.data(), (unsigned char *)&out[0]);
    mbedtls_aes_free(&aes);
    return b64urlEncode(out);
}
