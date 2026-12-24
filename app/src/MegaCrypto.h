// SPDX-License-Identifier: MIT
// MEGA client-side crypto on top of the bundled Mbed TLS (no Qt, no exceptions).
// Protocol as used by MEGA's own open-source clients: AES-128 keys, password
// key from PBKDF2-HMAC-SHA512 (v2 accounts) or the old 65536-round AES scheme
// (v1), RSA-encrypted session id, AES-CBC node attributes, AES-CTR file data.
// All byte strings are std::string; "b64" means MEGA's base64url without padding.
#ifndef MEGACRYPTO_H
#define MEGACRYPTO_H

#include <mbedtls/aes.h>
#include <string>

std::string b64urlDecode(const std::string &in);
std::string b64urlEncode(const std::string &in);

// data must be a multiple of 16 bytes; key 16 bytes.
std::string aesEcbEncrypt(const std::string &key, const std::string &data);
std::string aesEcbDecrypt(const std::string &key, const std::string &data);
std::string aesCbcDecryptZeroIv(const std::string &key, const std::string &data);

// v1 accounts: password key and user hash (uh) for the "us" login command.
std::string megaPrepareKeyV1(const std::string &passwordUtf8);
std::string megaUserHashV1(const std::string &emailLower, const std::string &passwordKey);
// v2 accounts: 32 bytes = password key (first 16) + user hash bytes (last 16).
std::string megaDeriveV2(const std::string &passwordUtf8, const std::string &salt);

// privk: the "privk" field decrypted with the master key (p, q, d, u as MPIs).
// csidB64: the "csid" field. Returns false on a malformed key or csid.
bool megaDecryptSid(const std::string &privkPlain, const std::string &csidB64, std::string *sidB64);

// Node key: k = owner-encrypted key bytes (16 folder / 32 file), decrypted with
// the master key. Files: aesKey = k[0..15] XOR k[16..31], iv = k[16..23].
bool megaNodeKey(const std::string &encKey, const std::string &masterKey, bool isFile,
                 std::string *aesKey, std::string *iv8);

// "a" attribute: AES-CBC (zero IV) of "MEGA{json}" padded with zeros. Returns the JSON or "".
// MEGA's proof of work (HTTP 402 + "X-Hashcash: 1:<easiness>:<time>:<token>").
// Finds a 4-byte nonce so that SHA-256(nonce || token repeated 262144 times)
// starts with a 32-bit big-endian value <= the easiness threshold.
// Returns the nonce in MEGA base64, or "" after maxSeconds. *tries counts hashes.
std::string megaHashcash(const std::string &tokenB64, int easiness, int maxSeconds, volatile int *tries);

std::string megaDecryptAttr(const std::string &attrB64, const std::string &aesKey);

// Streaming AES-CTR decryption of file data (counter = iv8 + 64-bit block index from 0).
class MegaCtr
{
public:
    MegaCtr(const std::string &aesKey, const std::string &iv8);
    ~MegaCtr();
    void process(const char *in, size_t len, char *out);

private:
    mbedtls_aes_context m_aes;
    unsigned char m_nonce[16];
    unsigned char m_stream[16];
    size_t m_off;
};

// MEGA upload MAC: CBC-MAC of each chunk (IV = nonce||nonce, zero-padded last
// block), chained into the file MAC; metaMac() gives the 8-byte meta MAC.
class MegaMac
{
public:
    MegaMac(const std::string &aesKey, const std::string &nonce8);
    ~MegaMac();
    void addChunk(const char *data, size_t len);
    std::string metaMac();

private:
    mbedtls_aes_context m_aes;
    unsigned char m_nonce[8];
    unsigned char m_file[16];
};

// Upload chunk boundaries (as MEGA's SDK): 128 KiB, 256 KiB, ... 1 MiB, then 1 MiB each.
long long megaChunkEnd(long long start, long long size);

// Cryptographically random bytes (Mbed TLS CTR-DRBG).
std::string megaRandom(size_t n);

// Encrypted node attribute "MEGA{json}" (zero-padded, AES-CBC zero IV), MEGA base64.
std::string megaEncryptAttr(const std::string &json, const std::string &aesKey);

#endif
