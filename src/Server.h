#ifndef SERVER_H
#define SERVER_H

#include <unordered_map>
#include <vector>
#include <set>
#include <algorithm>
#include <omp.h>
#include <iterator>
#include "DSSE_Types.h"

// 定义并行阈值：只有当查询数量超过这个值时才开启多线程
// 对于简单的 Hash 查找，这个值通常需要 2000-5000 左右
#define PARALLEL_THRESHOLD 2000

class Server {
private:
    // EDB Component: Encrypted Index
    std::unordered_map<Block, Entry> Store;
    
    // EDB Component: Access Control List (关键修复：图1 Line 17)
    // 映射: FileID -> Set of UserIDs
    AccessListType AccessList;

    // State Management (Queue & Snapshot)
    // 映射: UserID -> List of Encrypted Update Tokens
    std::unordered_map<int, std::vector<Block>> Q_upd;
    
    // 映射: UserID -> Snapshot (在仿真中，我们直接存储Map对象以避免序列化开销)
    // 对应你的需求：Snapshot不加密直接上传/下载
    std::unordered_map<int, std::unordered_map<KeywordType, int>> S_snap;

public:
    Server() {}

    // --- Setup Phase ---
    // 初始化时接收空的或预置的 ACL
    void setup(const AccessListType& init_acl) {
        AccessList = init_acl;
    }

    // --- Share/Add Algorithm (Server Side) ---
    // 对应 Prompt 3: Server adds u to AccessList[id] and stores (addr, val)
    void applyShareUpdates(int u, 
                           IDType id,
                           const std::vector<std::pair<Block, Entry>>& L_idx, 
                           const std::vector<Block>& L_upd, 
                           bool mode_snapshot, 
                           const std::unordered_map<KeywordType, int>& snap_content) 
    {
        // 1. Update Access Control List (Critical Fix)
        AccessList[id].insert(u);

        // 2. Store Encrypted Index Data
        for (const auto& kv : L_idx) {
            Store[kv.first] = kv.second;
        }

        // 3. Manage State (Queue or Snapshot)
        if (mode_snapshot) {
            S_snap[u] = snap_content; // Direct copy (Simulation optimization)
            Q_upd[u].clear();
        } else {
            Q_upd[u].insert(Q_upd[u].end(), L_upd.begin(), L_upd.end());
        }
    }

    // --- Regular Update Algorithm (For existing authorized users) ---
    // 仅更新数据，不修改 ACL (除非是 Add 操作且之前已在 ACL 中，逻辑兼容)
    void applyRegularUpdates(int u, 
                             const std::vector<std::pair<Block, Entry>>& L_idx, 
                             const std::vector<Block>& L_upd, 
                             bool mode_snapshot, 
                             const std::unordered_map<KeywordType, int>& snap_content) 
    {
        // 1. Store Encrypted Index Data
        for (const auto& kv : L_idx) {
            Store[kv.first] = kv.second;
        }

        // 2. Manage State
        if (mode_snapshot) {
            S_snap[u] = snap_content;
            Q_upd[u].clear();
        } else {
            Q_upd[u].insert(Q_upd[u].end(), L_upd.begin(), L_upd.end());
        }
    }

    // --- Revoke / Unshare Algorithm ---
    // 对应 Prompt 2: Notify server to remove user from authorization list
    void revoke(int u, IDType id) {
        if (AccessList.count(id)) {
            AccessList[id].erase(u);
        }
        // Note: We do NOT delete old index entries, satisfying Forward Privacy 
        // by preventing access to FUTURE updates only.
    }

    // --- Data User State Retrieval ---
    // 仿真优化：直接返回 Snapshot 对象，Updates 仍需返回加密块
    void getState(int u, 
                  std::unordered_map<KeywordType, int>& out_snap, 
                  std::vector<Block>& out_updates) 
    {
        if (S_snap.count(u)) out_snap = S_snap[u];
        if (Q_upd.count(u)) out_updates = Q_upd[u];
    }

    // ==========================================
    //  核心修改：Search 算法优化
    // ==========================================
    std::vector<EncryptedResult> search(const std::vector<Block>& AddrTokens,

                          const std::vector<Block>& FilterTokens)
    {
        // 最终结果容器
        std::vector<EncryptedResult> final_results;

        int num_tokens = AddrTokens.size();

        for (int i = 0; i < num_tokens; ++i) {
            Block addr = AddrTokens[i];
            auto it = Store.find(addr);
            if (it == Store.end()) continue;

            const Entry& e = it->second;
            
            // Conjunctive Filtering
            bool isMatch = true;
            if (!FilterTokens.empty()) {
                for (const auto& ft : FilterTokens) {
                    bool found = false;
                    for (const auto& et : e.Tags) {
                        if (ft == et) { found = true; break; }
                    }
                    if (!found) { isMatch = false; break; }
                }
            }

            if (isMatch) {
                // i+1 because counter usually runs 1..c
                final_results.push_back({i + 1, e.val});
            }
        }
        return final_results;
    }
};

#endif