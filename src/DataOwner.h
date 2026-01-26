#ifndef DATA_OWNER_H
#define DATA_OWNER_H

#include "DSSE_Types.h"
#include "Server.h"
#include "CryptoUtils.h"
#include <unordered_map>
#include <vector>
#include <set>

class DataOwner {
private:
    std::unordered_map<int, DOUserKeys> Keys_user;
    
    // Global Counters (DO View)
    std::unordered_map<int, std::unordered_map<KeywordType, int>> Cnts_file;
    
    // Access Control List (DO Local View)
    AccessListType AccessList;

    // Robustness
    std::unordered_map<int, BloomFilter> CBF;
    std::unordered_map<int, int> Size_Q;
    int TAU_LIMIT = 1000;

    bool core_compute(int u, 
                      bool op, 
                      IDType id, 
                      const std::vector<KeywordType>& W_doc,
                      std::vector<std::pair<Block, Entry>>& out_idx,
                      std::vector<Block>& out_upd) 
    {
        if (Keys_user.find(u) == Keys_user.end()) return false;
        DOUserKeys& keys = Keys_user[u];

        for (KeywordType w : W_doc) {
            // 1. Robustness Check
            if (op) { // ADD
                if (CBF[u].Contains(w, id)) continue;
                CBF[u].Add(w, id);
            } else { // DEL
                if (!CBF[u].Contains(w, id)) continue;
                CBF[u].Remove(w, id);
            }

            // 2. Counter Update
            int c = ++Cnts_file[u][w];

            // 3. Generate Tags (Conjunctive)
            Entry entry;
            for (auto w_prime : W_doc) {
                if (w_prime == w) continue;
                entry.Tags.push_back(CryptoUtils::F_conj(keys.k_tag, w, w_prime));
            }

            // 4. Payload Construction (addr, val)
            Block data_blk;
            std::memcpy(data_blk.data, &id, sizeof(id));
            unsigned char op_byte = op ? 1 : 0;
            std::memcpy(data_blk.data + sizeof(id), &op_byte, 1);
            
            Block mask = CryptoUtils::F2(keys.k_prf, w, c);
            entry.val = data_blk ^ mask;

            Block addr = CryptoUtils::F1(keys.k_prf, w, c);
            out_idx.push_back({addr, entry});

            // 5. Update Token (Encrypted Queue)
            Block token = CryptoUtils::encrypt_aes(keys.k_st, w, c);
            out_upd.push_back(token);
        }

        // Check Snapshot Condition
        if (Size_Q[u] + out_upd.size() > (size_t)TAU_LIMIT) {
            Size_Q[u] = 0;
            return true; // Mode Snapshot
        } else {
            Size_Q[u] += out_upd.size();
            return false; // Mode Delta
        }
    }

public:
    DataOwner() {}

    long long last_comm_size = 0; // 存储最后一次操作的通信大小 (Bytes)

    void setTauLimit(int limit) { TAU_LIMIT = limit; }

    void setup(Server& server) {
        // Init EDB with ACL
        server.setup(AccessList);
    }

    DOUserKeys enrollUser(int u, int bf_size = 20000000) {
        DOUserKeys keys;
        keys.k_prf = CryptoUtils::genKey();
        keys.k_st = CryptoUtils::genKey();
        keys.k_tag = CryptoUtils::genKey();
        Keys_user[u] = keys;
        
        CBF[u] = BloomFilter(bf_size, 4);
        Size_Q[u] = 0;
        Cnts_file[u] = {};
        
        return keys;
    }

    // --- Share Algorithm (For Add/Insert) ---
    void share(Server& server, int u, IDType id, const std::vector<KeywordType>& W_doc) {
        AccessList[id].insert(u);

        std::vector<std::pair<Block, Entry>> L_idx;
        std::vector<Block> L_upd;
        
        bool mode_snap = core_compute(u, true, id, W_doc, L_idx, L_upd);

        // --- 真实计算通信开销 ---
        last_comm_size = 0;
        // 1. L_idx 大小 (所有模式都要发)
        // 序列化开销：vector size(8) + sum(addr(32) + entry_size)
        last_comm_size += 8; 
        for(const auto& kv : L_idx) {
            last_comm_size += 32; // addr
            last_comm_size += get_entry_size(kv.second);
        }

        if (mode_snap) {
            // 2. Snapshot 模式：通信包含 Snapshot 大小
            // 真实获取当前 map 并计算
            last_comm_size += get_snapshot_size(Cnts_file[u]);
            // 真实调用
            server.applyShareUpdates(u, id, L_idx, {}, true, Cnts_file[u]);
        } else {
            // 3. Queue 模式：通信包含 L_upd 大小
            last_comm_size += 8 + (L_upd.size() * 32); // L_upd vector
            // 真实调用
            server.applyShareUpdates(u, id, L_idx, L_upd, false, {});
        }
    }

    // --- Update Algorithm (For Delete/Modify existing) ---
    void update(Server& server, bool op, IDType id, const std::vector<KeywordType>& W_doc) {
        if (AccessList.find(id) == AccessList.end()) return;
        auto& users = AccessList[id];
        
        // 注意：Update 可能涉及多个用户，这里我们累加所有用户的通信量，或者只看单播
        // 为了实验简便，我们假设 Update 实验通常关注单用户开销，或者在此处累加
        long long batch_comm_size = 0;

        for (int u : users) {
            std::vector<std::pair<Block, Entry>> L_idx;
            std::vector<Block> L_upd;
            
            bool mode_snap = core_compute(u, op, id, W_doc, L_idx, L_upd);

            // 计算当前用户的包大小
            long long current_size = 8; // L_idx header
            for(const auto& kv : L_idx) {
                current_size += 32 + get_entry_size(kv.second);
            }

            if (mode_snap) {
                current_size += get_snapshot_size(Cnts_file[u]);
                server.applyRegularUpdates(u, L_idx, {}, true, Cnts_file[u]);
            } else {
                current_size += 8 + (L_upd.size() * 32);
                server.applyRegularUpdates(u, L_idx, L_upd, false, {});
            }
            batch_comm_size += current_size;
        }
        last_comm_size = batch_comm_size;
    }

    void revoke(Server& server, int u, IDType id) {
        if (AccessList.count(id)) {
            AccessList[id].erase(u);
        }
        server.revoke(u, id);
    }
};

#endif