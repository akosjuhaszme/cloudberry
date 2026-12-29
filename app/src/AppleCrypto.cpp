// SPDX-License-Identifier: MIT
#include "AppleCrypto.h"

#include <string.h>

#include <mbedtls/bignum.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/sha256.h>
#include <psa/crypto.h>

namespace {

const size_t kWidth = 256; // bytes of N

// RFC 5054, appendix A, the 2048-bit group; its generator is 2.
const char *const kPrime =
    "AC6BDB41324A9A9BF166DE5E1389582FAF72B6651987EE07FC3192943DB56050"
    "A37329CBB4A099ED8193E0757767A13DD52312AB4B03310DCD7F48A9DA04FD50"
    "E8083969EDB767B0CF6095179A163AB3661A05FBD5FAAAE82918A9962F0B93B8"
    "55F97993EC975EEAA80D740ADBF4FF747359D041D5C33EA71D281E446B14773B"
    "CA97B43A23FB801676BD207A436C6481F1D2B9078717461A5B9D32E688F87748"
    "544523B524B0D57D5EA77A2775D2ECFA032CFBDBF52FB3786160279004E57AE6"
    "AF874E7303CE53299CCC041C7BC308D82A5698F3A8D0C38271AE35F8E9DBFBB6"
    "94B5C803D89F7AE435DE236D525F54759B65E372FCD68EF20FA7111F9E4AFF73";

const unsigned char *bytes(const std::string &s)
{
    return reinterpret_cast<const unsigned char *>(s.data());
}

std::string sha256(const std::string &data)
{
    unsigned char out[32];
    if (mbedtls_sha256(bytes(data), data.size(), out, 0) != 0)
        return std::string();
    return std::string(reinterpret_cast<const char *>(out), sizeof out);
}

struct Mpi {
    mbedtls_mpi v;
    Mpi() { mbedtls_mpi_init(&v); }
    ~Mpi() { mbedtls_mpi_free(&v); }
    bool read(const std::string &s) { return mbedtls_mpi_read_binary(&v, bytes(s), s.size()) == 0; }
    // Left-padded to the length of N.
    std::string padded() const
    {
        unsigned char out[kWidth];
        if (mbedtls_mpi_write_binary(&v, out, sizeof out) != 0)
            return std::string();
        return std::string(reinterpret_cast<const char *>(out), sizeof out);
    }
private:
    Mpi(const Mpi &);
    Mpi &operator=(const Mpi &);
};

bool group(Mpi *n, Mpi *g)
{
    return mbedtls_mpi_read_string(&n->v, 16, kPrime) == 0 && mbedtls_mpi_lset(&g->v, 2) == 0;
}

// What Apple uses in place of the password.
std::string stretched(const std::string &password, const std::string &protocol, const std::string &salt, unsigned iterations)
{
    std::string in = sha256(password);
    if (protocol == "s2k_fo") {
        static const char digits[] = "0123456789abcdef";
        std::string hex;
        for (size_t i = 0; i < in.size(); ++i) {
            const unsigned char c = (unsigned char)in[i];
            hex += digits[c >> 4];
            hex += digits[c & 15];
        }
        in = hex;
    } else if (protocol != "s2k") {
        return std::string();
    }
    unsigned char out[32];
    if (mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, bytes(in), in.size(), bytes(salt), salt.size(),
                                      iterations, sizeof out, out) != 0)
        return std::string();
    return std::string(reinterpret_cast<const char *>(out), sizeof out);
}

} // namespace

std::string srpPublic(const std::string &a)
{
    Mpi n, g, x, r;
    if (a.empty() || !group(&n, &g) || !x.read(a) || mbedtls_mpi_exp_mod(&r.v, &g.v, &x.v, &n.v, 0) != 0)
        return std::string();
    return r.padded();
}

bool srpProve(const std::string &user, const std::string &password, const std::string &protocol,
              const std::string &salt, const std::string &serverB, unsigned iterations,
              const std::string &privateA, SrpProof *proof)
{
    Mpi n, g, a, b, k, u, x, v, t, s;
    // The upper limit only keeps a bad answer from freezing the phone.
    if (iterations == 0 || iterations > 1000000 || salt.empty() || serverB.size() > kWidth)
        return false;
    if (!group(&n, &g) || !a.read(privateA) || !b.read(serverB) || mbedtls_mpi_mod_mpi(&t.v, &b.v, &n.v) != 0
            || mbedtls_mpi_cmp_int(&t.v, 0) == 0)
        return false;
    const std::string publicA = srpPublic(privateA), publicB = b.padded();
    const std::string key = stretched(password, protocol, salt, iterations);
    if (publicA.empty() || publicB.empty() || key.empty())
        return false;
    if (!k.read(sha256(n.padded() + g.padded())) || !u.read(sha256(publicA + publicB)) || mbedtls_mpi_cmp_int(&u.v, 0) == 0
            || !x.read(sha256(salt + sha256(":" + key))))
        return false;
    // S = (B - k * g^x) ^ (a + u * x) mod N
    if (mbedtls_mpi_exp_mod(&v.v, &g.v, &x.v, &n.v, 0) != 0
            || mbedtls_mpi_mul_mpi(&t.v, &k.v, &v.v) != 0
            || mbedtls_mpi_sub_mpi(&t.v, &b.v, &t.v) != 0
            || mbedtls_mpi_mod_mpi(&t.v, &t.v, &n.v) != 0
            || mbedtls_mpi_mul_mpi(&s.v, &u.v, &x.v) != 0
            || mbedtls_mpi_add_mpi(&s.v, &s.v, &a.v) != 0
            || mbedtls_mpi_exp_mod(&v.v, &t.v, &s.v, &n.v, 0) != 0)
        return false;
    proof->key = sha256(v.padded());

    std::string mix = sha256(n.padded());
    const std::string hashG = sha256(g.padded());
    for (size_t i = 0; i < mix.size() && i < hashG.size(); ++i)
        mix[i] = char(mix[i] ^ hashG[i]);
    std::string name = user;
    for (size_t i = 0; i < name.size(); ++i)
        if (name[i] >= 'A' && name[i] <= 'Z')
            name[i] = char(name[i] - 'A' + 'a');
    proof->m1 = sha256(mix + sha256(name) + salt + publicA + publicB + proof->key);
    proof->m2 = sha256(publicA + proof->m1 + proof->key);
    return true;
}

std::string randomBytes(size_t count)
{
    std::string s(count, '\0');
    if (count == 0 || psa_generate_random(reinterpret_cast<unsigned char *>(&s[0]), count) != PSA_SUCCESS)
        return std::string();
    return s;
}
