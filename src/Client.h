#ifndef CLIENT_H
#define CLIENT_H

#include "DSSE_Types.h"
#include "Server.h"
#include "CryptoUtils.h"
#include <unordered_map>
#include <algorithm>
#include <vector>
#include <set>

struct UserKeys {
    KeyType k_prf, k_st, k_tag;
};

class Client {
private:
    std::unordered_map<int, UserKeys> Keys_user;
    
    // Global Counters (DO View)
    std::unordered_map<int, std::unordered_map<KeywordType, int>> Cnts_file;
    
    // Robustness
    std::unordered_map<int, BloomFilter> CBF;
    std::unordered_map<int, int> Size_Q;
    // 修改：去掉 const，改为成员变量
    int TAU_LIMIT = 1000;

    // Local State (DU View)
    std::unordered_map<int, std::unordered_map<KeywordType, int>> Local_cnt; 

public:
    Client() {}

    void setup(Server& server) {
        // Setup implicit
    }

    // 修改：增加设置 TAU_LIMIT 的方法
    void setTauLimit(int limit) {
        TAU_LIMIT = limit;
    }

    // 修改：enrollUser 支持传入 bloom filter size (m)
    void enrollUser(int u, int bf_size = 20000000) { // 默认 20M
        UserKeys keys;
        keys.k_prf = CryptoUtils::genKey();
        keys.k_st = CryptoUtils::genKey();
        keys.k_tag = CryptoUtils::genKey();
        Keys_user[u] = keys;
        
        // 使用传入的 bf_size
        CBF[u] = BloomFilter(bf_size, 4); 
        Size_Q[u] = 0;
        Local_cnt[u] = {}; 
    }

    // Alg 6: Update
    void update(Server& server, bool op, KeywordType w, IDType id, const std::vector<KeywordType>& W_doc, int u = 0) {
        if (Keys_user.find(u) == Keys_user.end()) enrollUser(u);
        UserKeys& keys = Keys_user[u];
        
        std::vector<std::pair<Block, Entry>> L_idx;
        std::vector<Block> L_upd;

        // 1. Robustness Check
        if (op) { 
            if (CBF[u].Contains(w, id)) return; // If saturated, this blocks everything!
            CBF[u].Add(w, id);
        } else { 
            if (!CBF[u].Contains(w, id)) return;
            CBF[u].Remove(w, id);
        }

        // 2. Update Counter
        int c = ++Cnts_file[u][w];

        // 3. Generate Tags
        Entry entry;
        for (auto w_prime : W_doc) {
            if (w_prime == w) continue;
            entry.Tags.push_back(CryptoUtils::F_conj(keys.k_tag, w, w_prime));
        }

        // 4. Payload
        Block data_blk;
        std::memcpy(data_blk.data, &id, sizeof(id));
        unsigned char op_byte = op ? 1 : 0;
        std::memcpy(data_blk.data + sizeof(id), &op_byte, 1);
        
        Block mask = CryptoUtils::F2(keys.k_prf, w, c);
        entry.val = data_blk ^ mask;

        Block addr = CryptoUtils::F1(keys.k_prf, w, c);
        L_idx.push_back({addr, entry});
        L_upd.push_back(CryptoUtils::F1(keys.k_st, w, c)); 

        // 5. Queue & Send
        bool mode_snap = false;
        Block C_snap;
        if (Size_Q[u] + L_upd.size() > (size_t)TAU_LIMIT) {
            mode_snap = true;
            Size_Q[u] = 0;
            C_snap = CryptoUtils::genKey();
        } else {
            Size_Q[u] += L_upd.size();
        }

        server.applyUpdates(u, L_idx, L_upd, mode_snap, C_snap);
    }

    // Alg 7: Search
    std::vector<IDType> conjunctiveSearch(Server& server, std::vector<KeywordType> keywords, int u = 0) {
        if (Keys_user.find(u) == Keys_user.end()) return {};
        UserKeys& keys = Keys_user[u];

        // Phase 1: State Synchronization (CRITICAL FOR BENCHMARK)
        // Ensure Local_cnt matches Cnts_file, otherwise c_max = 0
        for(auto kw : keywords) {
            Local_cnt[u][kw] = Cnts_file[u][kw];
        }

        // Phase 2: Optimization
        struct KWItem { KeywordType w; int cnt; };
        std::vector<KWItem> sorted_q;
        for(auto w : keywords) {
            sorted_q.push_back({w, Local_cnt[u][w]});
        }
        
        // If any keyword has 0 count in conjunction, result is empty
        for(auto& item : sorted_q) {
            if(item.cnt == 0) return {};
        }

        std::sort(sorted_q.begin(), sorted_q.end(), [](const KWItem& a, const KWItem& b){
            return a.cnt < b.cnt;
        });

        KeywordType w_min = sorted_q[0].w;
        int c_max = sorted_q[0].cnt;

        // Phase 3: Tokens
        std::vector<Block> AddrTokens;
        std::vector<Block> FilterTokens;
        AddrTokens.reserve(c_max);
        
        for(int i=1; i<=c_max; ++i) {
            AddrTokens.push_back(CryptoUtils::F1(keys.k_prf, w_min, i));
        }

        for(size_t i=1; i<sorted_q.size(); ++i) {
            FilterTokens.push_back(CryptoUtils::F_conj(keys.k_tag, w_min, sorted_q[i].w));
        }

        // Phase 4: Server
        auto resp = server.search(u, AddrTokens, FilterTokens);

        // Phase 5: Reconstruction
        std::vector<IDType> final_res;
        std::set<IDType> temp_set; 

        for(auto& res : resp.Results) {
            Block mask = CryptoUtils::F2(keys.k_prf, w_min, res.idx);
            Block plain = res.val ^ mask;

            IDType id;
            unsigned char op_byte;
            std::memcpy(&id, plain.data, sizeof(id));
            std::memcpy(&op_byte, plain.data + sizeof(id), 1);

            if (op_byte == 1) temp_set.insert(id);
            else temp_set.erase(id);
        }

        final_res.assign(temp_set.begin(), temp_set.end());
        return final_res;
    }
};

#endif