#ifndef DSSE_TYPES_H
#define DSSE_TYPES_H

#include <cstdint>
#include <vector>
#include <cstring>
#include <array>
#include <functional>
#include <iostream>
#include <cmath>
#include <unordered_map>
#include <set>

// --- Basic Types ---
struct Block {
    unsigned char data[32];

    Block() { std::memset(data, 0, 32); }
    Block(const Block& other) { std::memcpy(data, other.data, 32); }
    
    Block& operator=(const Block& other) {
        if (this != &other) std::memcpy(data, other.data, 32);
        return *this;
    }

    bool operator==(const Block& other) const { return std::memcmp(data, other.data, 32) == 0; }
    bool operator!=(const Block& other) const { return !(*this == other); }
    bool operator<(const Block& other) const { return std::memcmp(data, other.data, 32) < 0; }
};

namespace std {
    template <> struct hash<Block> {
        std::size_t operator()(const Block& k) const {
            uint64_t h1, h2;
            std::memcpy(&h1, k.data, 8);
            std::memcpy(&h2, k.data + 8, 8);
            return std::hash<uint64_t>{}(h1 ^ h2);
        }
    };
}

using KeyType = Block;
using IDType = uint64_t;
using KeywordType = uint64_t;

// --- Access Control List Type ---
using AccessListType = std::unordered_map<IDType, std::set<int>>;

// --- User Keys Structure (Moved here to be visible to both Owner and User) ---
struct DOUserKeys {
    KeyType k_prf, k_st, k_tag;
};

inline Block operator^(const Block& a, const Block& b) {
    Block res;
    for (int i = 0; i < 32; ++i) res.data[i] = a.data[i] ^ b.data[i];
    return res;
}

// --- Robustness: Counting Bloom Filter ---
class BloomFilter {
private:
    std::vector<uint8_t> counters;
    int m; 
    int k; 

    uint64_t mix(uint64_t h) const {
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccd;
        h ^= h >> 33;
        h *= 0xc4ceb9fe1a85ec53;
        h ^= h >> 33;
        return h;
    }

    int get_slot(uint64_t w, uint64_t id, int seed) const {
        uint64_t h = mix(w) ^ mix(id) ^ mix((uint64_t)seed * 0x9e3779b97f4a7c15);
        return h % m;
    }

public:
    BloomFilter(int size = 20000000, int hashes = 4) : m(size), k(hashes) {
        counters.resize(m, 0);
    }

    void Add(uint64_t w, uint64_t id) {
        for(int i=0; i<k; ++i) {
            int idx = get_slot(w, id, i);
            if(counters[idx] < 255) counters[idx]++;
        }
    }

    void Remove(uint64_t w, uint64_t id) {
        for(int i=0; i<k; ++i) {
            int idx = get_slot(w, id, i);
            if(counters[idx] > 0) counters[idx]--;
        }
    }

    bool Contains(uint64_t w, uint64_t id) const {
        for(int i=0; i<k; ++i) {
            if(counters[get_slot(w, id, i)] == 0) return false;
        }
        return true;
    }
};

struct Entry {
    Block val; 
    std::vector<Block> Tags; 
};

struct EncryptedResult {
    int idx; 
    Block val;
};

// Update Modes
enum UpdateMode {
    MODE_ADD_UPDATES = 0,
    MODE_SNAPSHOT = 1
};

struct RevokeCmd {
    int u;      
    uint64_t id; 
};

// 在 DSSE_Types.h 末尾添加
inline size_t get_entry_size(const Entry& e) {
    // Block val(32) + Tags(vector size * 32) + vector overhead(8)
    return 32 + 8 + (e.Tags.size() * 32);
}

inline size_t get_snapshot_size(const std::unordered_map<KeywordType, int>& cnts) {
    // 真实序列化：Count(8 bytes) + Entries * (Keyword(8) + Counter(4))
    // 这是一个紧凑的二进制序列化估算
    return 8 + cnts.size() * (sizeof(KeywordType) + sizeof(int));
}

#endif