#include <iostream>
#include <vector>
#include <chrono>
#include <string>
#include <cstdlib>
#include <numeric>
#include <algorithm>
#include <random>

#include "Client.h"
#include "Server.h"

using namespace std;
using namespace std::chrono;

// Prevent compiler optimization
void touch(size_t val) {
    volatile size_t sink = val;
    (void)sink;
}

void run_mixed_ops(Client& client, Server& server, KeywordType kw, int valid_base_size, int ratio, int type) {
    // 1. Valid Insert
    for (int i = 0; i < valid_base_size; ++i) {
        client.update(server, true, kw, (IDType)i, {kw});
    }
    int noise_ops = (long long)valid_base_size * ratio / 100;
    if (type == 1) { // Dup Insert
        for (int i = 0; i < noise_ops; ++i) {
            IDType dup_id = (IDType)(rand() % valid_base_size);
            client.update(server, true, kw, dup_id, {kw});
        }
    } else if (type == 2) { // Inv Del
        for (int i = 0; i < noise_ops; ++i) {
            IDType inv_id = (IDType)(valid_base_size + 1000000 + i); 
            client.update(server, false, kw, inv_id, {kw});
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        cout << "Usage: ./rocq_benchmark [mode]" << endl;
        return -1;
    }
    string mode = argv[1];
    srand(42); 

    // Warm-up
    {
        Server warm_server; 
        Client warm_client; warm_client.setup(warm_server);
        KeywordType w_warm = 99999;
        for(int i=0; i<100; ++i) warm_client.update(warm_server, true, w_warm, (IDType)i, {w_warm});
        auto res = warm_client.conjunctiveSearch(warm_server, {w_warm});
        touch(res.size());
    }

    // Exp 1: Dimension vs Multi-keyword
    if (mode == "dim_multi") {
        vector<int> base_sizes = {1000, 10000, 30000, 50000, 100000};
        vector<int> k_counts = {2, 4, 6, 8, 10};
        cout << "Base_Data_Size,Num_Keywords,Search_Time_ms" << endl;

        for (int base : base_sizes) {
            Server server;
            Client client; client.setup(server);
            
            int max_k = 10;
            vector<KeywordType> all_keywords;
            for(int k=1; k<=max_k; ++k) all_keywords.push_back(1000+k);

            // Insert: base files, each has ALL 10 keywords
            for(int i=0; i<base; ++i) {
                 IDType id = (IDType)i;
                 for (auto kw : all_keywords) {
                     client.update(server, true, kw, id, all_keywords);
                 }
            }

            for (int k : k_counts) {
                vector<KeywordType> search_kws;
                for(int j=0; j<k; ++j) search_kws.push_back(all_keywords[j]);

                auto start = high_resolution_clock::now();
                auto res = client.conjunctiveSearch(server, search_kws);
                auto end = high_resolution_clock::now();
                
                touch(res.size()); // Ensure executed
                
                cout << base << "," << k << "," << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    // Exp 2: Dominance
    else if (mode == "dom_multi") {
        vector<int> small_sizes = {100, 500, 1000, 3000, 5000};
        vector<int> large_sizes = {10000, 30000, 50000, 70000, 90000, 100000};
        cout << "Small_Size,Large_Size,Search_Time_ms" << endl;

        for (int small : small_sizes) {
            for (int large : large_sizes) {
                Server server;
                Client client; client.setup(server);
                KeywordType kw_s = 2001, kw_l = 2002;
                vector<KeywordType> both = {kw_s, kw_l};
                vector<KeywordType> just_l = {kw_l};

                for(int i=0; i<small; ++i) {
                     IDType id = (IDType)i;
                     client.update(server, true, kw_s, id, both);
                     client.update(server, true, kw_l, id, both);
                }
                for(int i=small; i<large; ++i) {
                     IDType id = (IDType)i;
                     client.update(server, true, kw_l, id, just_l);
                }

                auto start = high_resolution_clock::now();
                auto res = client.conjunctiveSearch(server, {kw_s, kw_l});
                auto end = high_resolution_clock::now();
                touch(res.size());
                cout << small << "," << large << "," << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    // Exp 3: Update Latency
    else if (mode == "upd_comp") {
        vector<int> db_sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        KeywordType kw = 3001;
        int batch = 100;
        cout << "Op_Type,DB_Size,Time_us" << endl;

        for (int size : db_sizes) {
            Server server;
            Client client; client.setup(server);
            for(int i=0; i<size-batch; ++i) client.update(server, true, kw, (IDType)i, {kw});
            
            auto start = high_resolution_clock::now();
            for(int i=size-batch; i<size; ++i) client.update(server, true, kw, (IDType)i, {kw});
            auto end = high_resolution_clock::now();
            cout << "Insert," << size << "," << duration<double, micro>(end - start).count() / batch << endl;

            start = high_resolution_clock::now();
            for(int i=size-batch; i<size; ++i) client.update(server, false, kw, (IDType)i, {kw});
            end = high_resolution_clock::now();
            cout << "Delete," << size << "," << duration<double, micro>(end - start).count() / batch << endl;
        }
    }
    // Exp 4: Robustness - Dup
    else if (mode == "rob_dup") {
        vector<int> ratios = {0, 20, 40, 60, 80};
        vector<int> sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        cout << "Dup_Ratio,Valid_Size,Search_Time_ms" << endl;

        for (int ratio : ratios) {
            for (int size : sizes) {
                Server server;
                Client client; client.setup(server);
                KeywordType kw = 4001;
                run_mixed_ops(client, server, kw, size, ratio, 1);
                
                auto start = high_resolution_clock::now();
                auto res = client.conjunctiveSearch(server, {kw});
                auto end = high_resolution_clock::now();
                touch(res.size());
                cout << ratio << "%," << size << "," << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    // Exp 5: Robustness - Inv
    else if (mode == "rob_inv") {
        vector<int> ratios = {0, 20, 40, 60, 80};
        vector<int> sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        cout << "Inv_Ratio,Valid_Size,Search_Time_ms" << endl;

        for (int ratio : ratios) {
            for (int size : sizes) {
                Server server;
                Client client; client.setup(server);
                KeywordType kw = 5001;
                run_mixed_ops(client, server, kw, size, ratio, 2);
                
                auto start = high_resolution_clock::now();
                auto res = client.conjunctiveSearch(server, {kw});
                auto end = high_resolution_clock::now();
                touch(res.size());
                cout << ratio << "%," << size << "," << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    // Exp 6: Efficiency - Valid Del
    else if (mode == "rob_val") {
        vector<int> ratios = {0, 20, 40, 60, 80};
        vector<int> sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        cout << "Val_Del_Ratio,Initial_Size,Search_Time_ms" << endl;

        for (int ratio : ratios) {
            for (int size : sizes) {
                Server server;
                Client client; client.setup(server);
                KeywordType kw = 6001;
                for(int i=0; i<size; ++i) client.update(server, true, kw, (IDType)i, {kw});
                
                int del_cnt = (long long)size * ratio / 100;
                for(int i=0; i<del_cnt; ++i) client.update(server, false, kw, (IDType)i, {kw});

                auto start = high_resolution_clock::now();
                auto res = client.conjunctiveSearch(server, {kw});
                auto end = high_resolution_clock::now();
                touch(res.size());
                cout << "删除多少：" << ratio << "%," << size << ",返回结果有多少" << res.size() << endl;
                cout << ratio << "%," << size << "," << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    return 0;
}