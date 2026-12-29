// SPDX-License-Identifier: MIT
// The parts of Apple's sign-in that need no Qt. From SyncBerry (app/src/IcloudCrypto.*).
#ifndef APPLECRYPTO_H
#define APPLECRYPTO_H

#include <string>

// SRP-6a as Apple uses it (RFC 5054, 2048 bit, SHA-256, no user name in x). It
// proves the password to Apple without sending it. All values are raw bytes.
struct SrpProof {
    std::string m1, m2, key;
};
// The public value A for a random private value a; empty on error.
std::string srpPublic(const std::string &a);
// protocol: "s2k" or "s2k_fo", as Apple chose. False if the challenge is unusable.
bool srpProve(const std::string &user, const std::string &password, const std::string &protocol,
              const std::string &salt, const std::string &b, unsigned iterations,
              const std::string &a, SrpProof *proof);

// Empty on error. Needs tlsHttpGlobalInit().
std::string randomBytes(size_t count);

#endif
