#ifndef DATA_USER_H
#define DATA_USER_H

#include "DSSE_Types.h"
#include "Server.h"
#include "CryptoUtils.h"
#include <unordered_map>
#include <vector>
#include <algorithm>

class DataUser {
private:
    int u_id;
    DOUserKeys keys; // Stores k_prf, k_st, k_tag

    // Local State (DU View)
    std::unordered_map<KeywordType, int> Local_cnt;

    // 辅助函数：估算 Map 的序列化大小 (Key 8 bytes + Value 4 bytes)
    size_t estimate_snapshot_size(const std::unordered_map<KeywordType, int>& map) {
        if (map.empty()) return 0;
        // 8 bytes for size header + (12 bytes per entry)
        return 8 + map.size() * (sizeof(KeywordType) + sizeof(int));
    }

public:
    DataUser(int id, DOUserKeys k) : u_id(id), keys(k) {}

    // 新增：记录最后一次同步下载的数据量 (Bytes)
    long long last_download_size = 0;

    size_t getMapSize() const {
        return Local_cnt.size();
    }

    void synchronize_exp7(Server& server) {
        std::unordered_map<KeywordType, int> snap_from_server;
        std::vector<Block> updates_from_server;

        // 1. Fetch State
        // 此时数据从 Server 传输到了 User，我们在这里统计通信量
        server.getState(u_id, snap_from_server, updates_from_server);

        // --- 统计下载通信量 ---
        last_download_size = 0;
        // 统计快照大小
        last_download_size += estimate_snapshot_size(snap_from_server);
        // 统计更新队列大小 (每个 Block 32 字节)
        last_download_size += updates_from_server.size() * 32; 
        // -------------------

        // 2. Apply Snapshot
        if (!snap_from_server.empty()) {
            Local_cnt = snap_from_server; 
        }

        // 3. Process Encrypted Updates
        // 编译器无法预知 decrypt_aes 的结果，只要我们在外部使用了 Local_cnt 的内容
        for (const auto& token : updates_from_server) {
            KeywordType w;
            int c;
            CryptoUtils::decrypt_aes(keys.k_st, token, w, c);
            Local_cnt[w] = c;
        }
    }

    // 核心修复：增加 volatile 阻止编译器优化循环内部
    void synchronize_exp9(Server& server) {
        std::unordered_map<KeywordType, int> snap_from_server;
        std::vector<Block> updates_from_server;

        // 1. Fetch State
        server.getState(u_id, snap_from_server, updates_from_server);

        // 2. Apply Snapshot
        if (!snap_from_server.empty()) {
            Local_cnt = snap_from_server; 
        }

        // 3. Process Encrypted Updates
        // 编译器无法预知 decrypt_aes 的结果，只要我们在外部使用了 Local_cnt 的内容
        for (const auto& token : updates_from_server) {
            KeywordType w;
            int c;
            CryptoUtils::decrypt_aes(keys.k_st, token, w, c);
            Local_cnt[w] = c;
        }
    }

    // 新增：计算状态校验和
    // 作用：强迫编译器执行前面的解密逻辑，否则无法算出这个值
    long long getChecksum() const {
        long long sum = 0;
        for(const auto& kv : Local_cnt) {
            // 将 Key 和 Value 混淆累加，确保每个解密出的值都被用到
            sum += ((long long)kv.first ^ (long long)kv.second);
        }
        return sum;
    }

    std::vector<IDType> search(Server& server, std::vector<KeywordType> keywords) {
        // --- Phase 1: State Synchronization ---
        std::unordered_map<KeywordType, int> snap_from_server;
        std::vector<Block> updates_from_server;

        // 1. Fetch State (Snapshot is plaintext map, Queue is encrypted blocks)
        server.getState(u_id, snap_from_server, updates_from_server);

        // 2. Apply Snapshot (Direct Copy as per Prompt 4)
        if (!snap_from_server.empty()) {
            Local_cnt = snap_from_server; 
        }

        // 3. Process Encrypted Updates
        // Prompt 4: "更新队列需要进行...解密操作"
        for (const auto& token : updates_from_server) {
            KeywordType w;
            int c;
            CryptoUtils::decrypt_aes(keys.k_st, token, w, c);
            Local_cnt[w] = c;
        }

        // --- Phase 2: Optimization (Least Frequent First) ---
        struct KWItem { KeywordType w; int cnt; };
        std::vector<KWItem> sorted_q;
        
        for(auto w : keywords) {
            int c = Local_cnt[w]; // Default 0 if not exists
            if (c == 0) return {}; // Optimization: 0 count means no conjunctive results
            sorted_q.push_back({w, c});
        }

        std::sort(sorted_q.begin(), sorted_q.end(), [](const KWItem& a, const KWItem& b){
            return a.cnt < b.cnt;
        });

        KeywordType w_min = sorted_q[0].w;
        int c_max = sorted_q[0].cnt;

        // --- Phase 3: Token Generation ---
        std::vector<Block> AddrTokens;
        std::vector<Block> FilterTokens;
        
        // Addr tokens for the least frequent keyword
        for(int i=1; i<=c_max; ++i) {
            AddrTokens.push_back(CryptoUtils::F1(keys.k_prf, w_min, i));
        }

        // Filter tokens for others
        for(size_t i=1; i<sorted_q.size(); ++i) {
            FilterTokens.push_back(CryptoUtils::F_conj(keys.k_tag, w_min, sorted_q[i].w));
        }

        // --- Phase 4: Server Search ---
        // 修改点：直接接收 vector，不再是 resp 对象
        std::vector<EncryptedResult> encrypted_results = server.search(AddrTokens, FilterTokens);

        // --- Phase 5: Reconstruction ---
        std::set<IDType> temp_set; 
        
        // 修改点：直接遍历 encrypted_results，不需要 .Results
        for(auto& res : encrypted_results) {
            // res.idx is the counter 'i'
            Block mask = CryptoUtils::F2(keys.k_prf, w_min, res.idx);
            Block plain = res.val ^ mask;

            IDType id;
            unsigned char op_byte;
            std::memcpy(&id, plain.data, sizeof(id));
            std::memcpy(&op_byte, plain.data + sizeof(id), 1);

            if (op_byte == 1) temp_set.insert(id);
            else temp_set.erase(id);
        }

        return std::vector<IDType>(temp_set.begin(), temp_set.end());
    }
};

#endif