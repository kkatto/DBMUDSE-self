#ifndef CRYPTO_UTILS_H
#define CRYPTO_UTILS_H

#include "DSSE_Types.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <cstring>
#include <vector>

class CryptoUtils {
public:
    static Block genKey() {
        Block b;
        if (RAND_bytes(b.data, 32) != 1) std::memset(b.data, 0, 32);
        return b;
    }

    // Generic PRF: HMAC-SHA256
    static Block PRF(const Block& key, const void* data, size_t len) {
        Block out;
        unsigned int outLen;
        HMAC(EVP_sha256(), key.data, 32, (const unsigned char*)data, len, out.data, &outLen);
        return out;
    }

    // F1: Address Generation -> PRF(k, w || c)
    static Block F1(const Block& key, KeywordType w, int c) {
        unsigned char buf[sizeof(w) + sizeof(c)];
        std::memcpy(buf, &w, sizeof(w));
        std::memcpy(buf + sizeof(w), &c, sizeof(c));
        return PRF(key, buf, sizeof(buf));
    }

    // F2: Mask Generation -> PRF(k, w || c)
    // To distinguish from F1, we can append a separator or use a different derived key.
    // For strict adherence to "F2(k, w||c)", if k is the same k_prf, we should simulate domain separation.
    static Block F2(const Block& key, KeywordType w, int c) {
        unsigned char buf[sizeof(w) + sizeof(c) + 1];
        std::memcpy(buf, &w, sizeof(w));
        std::memcpy(buf + sizeof(w), &c, sizeof(c));
        buf[sizeof(w) + sizeof(c)] = 0x01; // Separator for F2
        return PRF(key, buf, sizeof(buf));
    }

    // F_conj: Tag Generation -> PRF(k, w1 || w2)
    static Block F_conj(const Block& key, KeywordType w1, KeywordType w2) {
        unsigned char buf[sizeof(w1) + sizeof(w2)];
        std::memcpy(buf, &w1, sizeof(w1));
        std::memcpy(buf + sizeof(w1), &w2, sizeof(w2));
        return PRF(key, buf, sizeof(buf));
    }
};

#endif