#ifndef CRYPTO_UTILS_H
#define CRYPTO_UTILS_H

#include "DSSE_Types.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/aes.h>
#include <cstring>
#include <vector>
#include <stdexcept>

class CryptoUtils {
public:
    static Block genKey() {
        Block b;
        if (RAND_bytes(b.data, 32) != 1) std::memset(b.data, 0, 32);
        return b;
    }

    static Block PRF(const Block& key, const void* data, size_t len) {
        Block out;
        unsigned int outLen;
        HMAC(EVP_sha256(), key.data, 32, (const unsigned char*)data, len, out.data, &outLen);
        return out;
    }

    static Block F1(const Block& key, KeywordType w, int c) {
        unsigned char buf[sizeof(w) + sizeof(c)];
        std::memcpy(buf, &w, sizeof(w));
        std::memcpy(buf + sizeof(w), &c, sizeof(c));
        return PRF(key, buf, sizeof(buf));
    }

    static Block F2(const Block& key, KeywordType w, int c) {
        unsigned char buf[sizeof(w) + sizeof(c) + 1];
        std::memcpy(buf, &w, sizeof(w));
        std::memcpy(buf + sizeof(w), &c, sizeof(c));
        buf[sizeof(w) + sizeof(c)] = 0x01; 
        return PRF(key, buf, sizeof(buf));
    }

    static Block F_conj(const Block& key, KeywordType w1, KeywordType w2) {
        unsigned char buf[sizeof(w1) + sizeof(w2)];
        std::memcpy(buf, &w1, sizeof(w1));
        std::memcpy(buf + sizeof(w1), &w2, sizeof(w2));
        return PRF(key, buf, sizeof(buf));
    }

    // --- 新增：用于Update Queue的加密/解密 ---
    // 为了仿真方便，我们加密 (w || c)。假设 w=8字节, c=4字节 -> 12字节。
    // Block是32字节。我们用AES-128-ECB加密填充后的数据。
    
    static Block encrypt_aes(const Block& key, KeywordType w, int c) {
        Block out;
        unsigned char plaintext[16] = {0}; // AES block size
        std::memcpy(plaintext, &w, sizeof(w));
        std::memcpy(plaintext + sizeof(w), &c, sizeof(c));
        
        // 使用 key 的前16字节作为 AES key
        AES_KEY enc_key;
        AES_set_encrypt_key(key.data, 128, &enc_key);
        AES_encrypt(plaintext, out.data, &enc_key);
        return out;
    }

    static void decrypt_aes(const Block& key, const Block& ciphertext, KeywordType& w, int& c) {
        unsigned char plaintext[16];
        AES_KEY dec_key;
        AES_set_decrypt_key(key.data, 128, &dec_key);
        AES_decrypt(ciphertext.data, plaintext, &dec_key);
        
        std::memcpy(&w, plaintext, sizeof(w));
        std::memcpy(&c, plaintext + sizeof(w), sizeof(c));
    }
};

#endif