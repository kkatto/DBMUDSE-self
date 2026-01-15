#ifndef SERVER_H
#define SERVER_H

#include <unordered_map>
#include <vector>
#include <algorithm>
#include <omp.h>
#include "DSSE_Types.h"

class Server {
private:
    std::unordered_map<Block, Entry> Store;
    std::unordered_map<int, std::vector<Block>> Q_upd;
    std::unordered_map<int, Block> S_snap;

public:
    Server() {}

    // Alg 6: Apply Updates
    void applyUpdates(int u, 
                      const std::vector<std::pair<Block, Entry>>& L_idx, 
                      const std::vector<Block>& L_upd, 
                      bool mode_snapshot, 
                      const Block& C_snap) 
    {
        for (const auto& kv : L_idx) {
            Store[kv.first] = kv.second;
        }
        if (mode_snapshot) {
            S_snap[u] = C_snap;
            Q_upd[u].clear();
        } else {
            Q_upd[u].insert(Q_upd[u].end(), L_upd.begin(), L_upd.end());
        }
    }

    // Alg 7: Search
    struct SearchResponse {
        std::vector<EncryptedResult> Results;
        Block Snapshot;
        std::vector<Block> Updates;
    };

    SearchResponse search(int u, 
                          const std::vector<Block>& AddrTokens, 
                          const std::vector<Block>& FilterTokens) 
    {
        SearchResponse resp;
        
        // Simulating State Retrieval
        if (S_snap.count(u)) resp.Snapshot = S_snap[u];
        if (Q_upd.count(u)) resp.Updates = Q_upd[u];

        int num_tokens = AddrTokens.size();
        
        // Parallel Filter Search
        //#pragma omp parallel
        //{
        std::vector<EncryptedResult> local_res;
        
        //#pragma omp for schedule(dynamic)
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
                // Return i+1 because counter c starts at 1
                local_res.push_back({i + 1, e.val});
            }
            //}
            
            //#pragma omp critical
            //{
            //}
        }
        resp.Results.insert(resp.Results.end(), local_res.begin(), local_res.end());

        return resp;
    }
};

#endif