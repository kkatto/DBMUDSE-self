#include <iostream>
#include <vector>
#include <chrono>
#include <string>
#include <cstdlib>
#include <numeric>
#include <algorithm>
#include <random>
#include <iomanip>

#include "DataOwner.h"
#include "DataUser.h"
#include "Server.h"

using namespace std;
using namespace std::chrono;

// Prevent compiler optimization
void touch(size_t val) {
    volatile size_t sink = val;
    (void)sink;
}

// 【新增】基准测试函数：多次运行取平均值，消除抖动
// 适配 DataUser 接口
double benchmark_search(DataUser& user, Server& server, const vector<KeywordType>& keywords) {
    int repeats = 50; // 测试次数
    int warmup = 5;   // 预热次数
    vector<double> times;
    times.reserve(repeats);
    
    // 预热 (让 CPU 缓存和 TLB 热身)
    for(int i=0; i<warmup; ++i) {
        user.search(server, keywords);
    }

    // 正式测试
    for(int i=0; i<repeats; ++i) {
        auto start = high_resolution_clock::now();
        auto res = user.search(server, keywords);
        auto end = high_resolution_clock::now();
        
        touch(res.size()); 
        
        double ms = duration<double, milli>(end - start).count();
        times.push_back(ms);
    }

    // 排序
    sort(times.begin(), times.end());

    // 去掉最慢的 10% 和最快的 10% (抗脉冲干扰)
    int trim = repeats / 10; 
    double sum = 0;
    int count = 0;
    for(size_t i = trim; i < times.size() - trim; ++i) {
        sum += times[i];
        count++;
    }
    
    return sum / count;
}

// 【修改】混合操作函数，逻辑与方案一完全一致
// type 1 (Dup): size_param 是总大小 (Valid + Noise)
// type 2 (Inv): size_param 是有效大小 (Valid), Noise 是额外的
void run_mixed_ops(DataOwner& owner, Server& server, int u_id, KeywordType kw, int size_param, int ratio, int type, std::mt19937& rng) {
    int valid_ops;
    int noise_ops;

    if (type == 1) { 
        // Type 1: Dup Insert (重复插入)
        // 逻辑：总操作数固定 = size_param
        // Total = Valid + Noise
        long long noise_l = (long long)size_param * ratio / 100;
        noise_ops = (int)noise_l;
        valid_ops = size_param - noise_ops;
    } else { 
        // Type 2: Inv Del (无效删除)
        // 逻辑：有效数据量固定 = size_param
        // Noise 是额外的操作
        valid_ops = size_param;
        // 这里的 Noise 定义为 Valid 数量的百分比
        noise_ops = (long long)valid_ops * ratio / 100;
    }

    // 1. Valid Insert -> 使用 share 接口
    for (int i = 0; i < valid_ops; ++i) {
        owner.share(server, u_id, (IDType)i, {kw});
    }
    
    // 2. 执行噪声操作
    if (type == 1) { // Dup Insert
        if (valid_ops > 0) {
            std::uniform_int_distribution<int> dist(0, valid_ops - 1);
            for (int i = 0; i < noise_ops; ++i) {
                // 生成已存在的随机 ID
                IDType dup_id = (IDType)dist(rng);
                owner.share(server, u_id, dup_id, {kw});
            }
        }
    } else if (type == 2) { // Inv Del
        for (int i = 0; i < noise_ops; ++i) {
            // 生成肯定不存在的 ID
            IDType inv_id = (IDType)(valid_ops + 1000000 + i); 
            // 使用 update(false) 进行删除操作
            owner.update(server, false, inv_id, {kw});
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        cout << "Usage: ./rocq_benchmark [mode]" << endl;
        return -1;
    }
    string mode = argv[1];
    
    // 使用 C++11 随机数引擎
    std::mt19937 rng(42); 

    // Warm-up
    // {
    //     Server warm_server; 
    //     DataOwner warm_owner; warm_owner.setup(warm_server);
    //     int u_id = 1;
    //     DOUserKeys keys = warm_owner.enrollUser(u_id);
    //     DataUser warm_user(u_id, keys);

    //     KeywordType w_warm = 99999;
    //     for(int i=0; i<100; ++i) warm_owner.share(warm_server, u_id, (IDType)i, {w_warm});
    //     benchmark_search(warm_user, warm_server, {w_warm});
    // }

    // Exp 1: Dimension vs Multi-keyword
    if (mode == "dim_multi") {
        vector<int> base_sizes = {5000, 10000, 30000, 50000, 100000};
        vector<int> k_counts = {2, 4, 6, 8, 10};
        cout << "Base_Data_Size,Num_Keywords,Search_Time_ms" << endl;

        for (int base : base_sizes) {
            Server server;
            DataOwner owner; owner.setup(server);
            int u_id = 1;
            DOUserKeys keys = owner.enrollUser(u_id);
            DataUser user(u_id, keys);
            
            int max_k = 10;
            vector<KeywordType> all_keywords;
            for(int k=1; k<=max_k; ++k) all_keywords.push_back(1000+k);

            // Insert: base files
            for(int i=0; i<base; ++i) {
                 IDType id = (IDType)i;
                 for (auto kw : all_keywords) {
                     owner.share(server, u_id, id, all_keywords);
                 }
            }

            for (int k : k_counts) {
                vector<KeywordType> search_kws;
                for(int j=0; j<k; ++j) search_kws.push_back(all_keywords[j]);

                double avg_time = benchmark_search(user, server, search_kws);
                cout << base << "," << k << "," << avg_time << endl;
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
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                DOUserKeys keys = owner.enrollUser(u_id);
                DataUser user(u_id, keys);

                KeywordType kw_s = 2001, kw_l = 2002;
                vector<KeywordType> both = {kw_s, kw_l};
                vector<KeywordType> just_l = {kw_l};

                for(int i=0; i<small; ++i) {
                     IDType id = (IDType)i;
                     owner.share(server, u_id, id, both); 
                }
                for(int i=small; i<large; ++i) {
                     IDType id = (IDType)i;
                     owner.share(server, u_id, id, just_l); 
                }

                double avg_time = benchmark_search(user, server, {kw_s, kw_l});
                cout << small << "," << large << "," << avg_time << endl;
            }
        }
    }
    // Exp 3: Update Latency
    else if (mode == "upd_comp") {
        vector<int> db_sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        KeywordType kw = 3001;
        int batch = 1000; // 增大 batch 减少误差
        cout << "Op_Type,DB_Size,Time_us" << endl;

        for (int size : db_sizes) {
            Server server;
            DataOwner owner; owner.setup(server);
            int u_id = 1;
            owner.enrollUser(u_id); 

            // Pre-fill
            for(int i=0; i<size-batch; ++i) owner.share(server, u_id, (IDType)i, {kw});
            
            // Measure Insert (Share)
            auto start = high_resolution_clock::now();
            for(int i=size-batch; i<size; ++i) owner.share(server, u_id, (IDType)i, {kw});
            auto end = high_resolution_clock::now();
            cout << "Insert," << size << "," << duration<double, micro>(end - start).count() / batch << endl;

            // Measure Delete (Update op=false)
            start = high_resolution_clock::now();
            for(int i=size-batch; i<size; ++i) owner.update(server, false, (IDType)i, {kw});
            end = high_resolution_clock::now();
            cout << "Delete," << size << "," << duration<double, micro>(end - start).count() / batch << endl;
        }
    }
    // Exp 4: Robustness - Dup
    else if (mode == "rob_dup") {
        vector<int> ratios = {10, 30, 50, 70, 90};
        vector<int> sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        cout << "Dup_Ratio,Total_Ops,Search_Time_ms" << endl;

        for (int ratio : ratios) {
            for (int size : sizes) {
                Server server;
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                DOUserKeys keys = owner.enrollUser(u_id);
                DataUser user(u_id, keys);

                KeywordType kw = 4001;
                // type=1: Dup, size 是总大小
                run_mixed_ops(owner, server, u_id, kw, size, ratio, 1, rng);
                
                // 计算实际有效数据量，用于日志
                int real_count = size * (100 - ratio) / 100;
                cerr << "\r[RobDup] " << ratio << "% | Total " << size << " (Real " << real_count << ") ... " << flush;

                double avg_time = benchmark_search(user, server, {kw});
                cout << ratio << "%," << size << "," << avg_time << endl;
            }
        }
        cerr << endl;
    }
    // Exp 5: Robustness - Inv
    else if (mode == "rob_inv") {
        vector<int> ratios = {10, 30, 50, 70, 90};
        vector<int> sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        cout << "Inv_Ratio,Valid_Size,Search_Time_ms" << endl;

        for (int ratio : ratios) {
            for (int size : sizes) {
                Server server;
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                DOUserKeys keys = owner.enrollUser(u_id);
                DataUser user(u_id, keys);

                KeywordType kw = 5001;
                // type=2: Inv, size 是有效数据大小
                run_mixed_ops(owner, server, u_id, kw, size, ratio, 2, rng);
                
                cerr << "\r[RobInv] " << ratio << "% | Valid " << size << " ... " << flush;
                
                double avg_time = benchmark_search(user, server, {kw});
                cout << ratio << "%," << size << "," << avg_time << endl;
            }
        }
        cerr << endl;
    }
    // Exp 6: Efficiency - Valid Del
    else if (mode == "rob_val") {
        vector<int> ratios = {10, 30, 50, 70, 90};
        vector<int> sizes = {10000, 20000, 40000, 60000, 80000, 100000};
        cout << "Val_Del_Ratio,Initial_Size,Search_Time_ms" << endl;

        for (int ratio : ratios) {
            for (int size : sizes) {
                // 作用域隔离，确保重新初始化
                {
                    Server server;
                    DataOwner owner; owner.setup(server);
                    int u_id = 1;
                    DOUserKeys keys = owner.enrollUser(u_id);
                    DataUser user(u_id, keys);

                    KeywordType kw = 6001;
                    
                    // 1. 准备 ID 池
                    vector<IDType> all_ids(size);
                    std::iota(all_ids.begin(), all_ids.end(), 0);

                    // 2. 随机打乱 ID，保证删除的均匀性
                    std::shuffle(all_ids.begin(), all_ids.end(), rng);

                    // 3. 初始插入
                    for(int i=0; i<size; ++i) {
                        owner.share(server, u_id, (IDType)i, {kw});
                    }
                    
                    // 4. 随机删除指定比例
                    int del_cnt = (long long)size * ratio / 100;
                    for(int i=0; i<del_cnt; ++i) {
                        IDType id_to_delete = all_ids[i];
                        owner.update(server, false, id_to_delete, {kw});
                    }

                    cerr << "\r[RobVal] Ratio " << ratio << "% | Size " << size << "... " << flush;

                    double avg_time = benchmark_search(user, server, {kw});
                    cout << ratio << "%," << size << "," << avg_time << endl;
                }
            }
        }
        cerr << endl;
    }
    // -----------------------------------------------------------------------
    // Exp 7: TAU_LIMIT 通信开销优化分析 (DU 下载通信量测试): 验证混合策略在状态同步中的带宽优势
    // X轴：单次批处理的更新操作数量
    // 折线分类（图例）：不同的 TAU_LIMIT 设置（例如：$\tau=500$, $\tau=2000$, $\tau=5000$, $\tau=\infty$即纯增量）。
    // Y轴：DU下载的数据总大小（通信开销 KB/MB） 
    // -----------------------------------------------------------------------
    else if (mode == "tau_test_upload") {
        vector<int> batch_sizes = {100, 500, 1000, 2000, 3000, 5000};
        struct Strategy { string name; int tau; };
        vector<Strategy> strategies = {
            {"Pure_Delta", 99999999}, // TAU 无穷大
            {"Pure_Snapshot", 0},    // TAU 为 0
            {"Hybrid_Tau500", 500},
            {"Hybrid_Tau2000", 2000},
        };

        cout << "Strategy,Batch_Update_Count,Comm_Size_KB" << endl;

        for (auto& strat : strategies) {
            for (int batch : batch_sizes) {
                Server server;
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                owner.enrollUser(u_id); 
                owner.setTauLimit(strat.tau); 
                
                KeywordType base_kw = 7001;

                long long total_comm = 0;
                
                for(int i=0; i<batch; ++i) {
                    // 【关键修改】：使用 (base_kw + i) 作为关键字
                    // 这样第 i 次操作后，Map 大小为 i，Snapshot 大小也会随之线性增长
                    owner.share(server, u_id, (IDType)i, {(KeywordType)(base_kw + i)});
                    total_comm += owner.last_comm_size;
                }

                cout << strat.name << "," << batch << "," << total_comm / 1024.0 << endl;
            }
        }
    }
    else if (mode == "tau_test_download") {
        vector<int> pending_ops = {100, 500, 1000, 2000, 3000, 5000};
        
        struct Strategy { string name; int tau; };
        vector<Strategy> strategies = {
            {"Pure_Delta", 99999999}, // TAU 无穷大
            {"Pure_Snapshot", 0},    // TAU 为 0
            {"Hybrid_Tau500", 500},
            {"Hybrid_Tau2000", 2000},
        };

        cout << "Strategy,Accumulated_Ops,Download_Size_KB" << endl;

        for (auto& strat : strategies) {
            for (int n_ops : pending_ops) {
                Server server;
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                DOUserKeys keys = owner.enrollUser(u_id);
                DataUser user(u_id, keys);

                owner.setTauLimit(strat.tau);
                
                // --- 构造“高频冗余更新”场景 ---
                // 我们希望模拟 1000 个热点词被反复更新
                int unique_kw_count = 1000; 
                // 给关键字加一个大偏移量，防止与 id (0~N) 发生哈希碰撞
                KeywordType kw_offset = 1000000;

                for(int i=0; i<n_ops; ++i) {
                    // 关键修正：加上偏移量，确保 kw != id
                    KeywordType kw = (KeywordType)((i % unique_kw_count) + kw_offset);
                    owner.share(server, u_id, (IDType)i, {kw});
                }

                user.synchronize_exp7(server);
                
                cout << strat.name << "," << n_ops << "," 
                     << user.last_download_size / 1024.0 << endl;
            }
        }
    }
    // Exp 8: Share Scalability 多用户扩展性，分组折线图
    // X轴：授权用户组的大小（Number of Authorized Users，例如 1, 10, 50, 100）。
    // 折线分类：不同的文档包含的关键字数量（$|W|=10$, $|W|=50$, $|W|=100$）。
    // Y轴：执行 Share 算法的总耗时（ms）。
    else if (mode == "share_scale") {
        vector<int> user_counts = {1, 10, 20, 50, 80, 100};
        vector<int> doc_sizes = {10, 40, 70, 100}; 
        
        cout << "Num_Users,Doc_Kw_Count,Time_ms" << endl;

        for (int kw_count : doc_sizes) {
            vector<KeywordType> w_list;
            for(int i=0; i<kw_count; ++i) w_list.push_back(8000+i);

            for (int u_cnt : user_counts) {
                Server server;
                DataOwner owner; owner.setup(server);
                
                for(int u=1; u<=u_cnt; ++u) owner.enrollUser(u);

                auto start = high_resolution_clock::now();
                IDType file_id = 1;
                for(int u=1; u<=u_cnt; ++u) {
                    owner.share(server, u, file_id, w_list);
                }
                auto end = high_resolution_clock::now();

                cout << u_cnt << "," << kw_count << "," 
                     << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    // Exp 9: Sync Efficiency（簇状柱状图）
    /**
     * X轴：Server 端累积的历史更新条目数（Pending Updates Count）。

        簇（图例）：不同的同步策略
        Pure Delta Strategy（无快照，纯队列回放）
        Hybrid Strategy（方案二默认：快照 + 少量增量）

        Y轴：Data User 完成状态同步（State Sync）所需的时间（ms）。
     */
    else if (mode == "sync_eff") {
        vector<int> pending_updates = {1000, 5000, 10000, 20000, 50000};
        
        cout << "Pending_Ops,Strategy,Sync_Time_ms" << endl;

        for (int n_ops : pending_updates) {
            // --- Case 1: Pure Delta ---
            {
                Server server;
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                DOUserKeys keys = owner.enrollUser(u_id);
                DataUser user(u_id, keys);

                owner.setTauLimit(99999999); 

                for(int i=0; i<n_ops; ++i) {
                    owner.share(server, u_id, (IDType)i, {(KeywordType)(i + 1000000)});
                }
                
                auto start = high_resolution_clock::now();
                user.synchronize_exp9(server);
                auto end = high_resolution_clock::now();
                
                cout << n_ops << ",Pure_Delta," << duration<double, milli>(end - start).count() << endl;
            }

            // --- Case 2: Snapshot ---
            {
                Server server;
                DataOwner owner; owner.setup(server);
                int u_id = 1;
                DOUserKeys keys = owner.enrollUser(u_id);
                DataUser user(u_id, keys);

                owner.setTauLimit(500); 

                for(int i=0; i<n_ops; ++i) {
                    owner.share(server, u_id, (IDType)i, {(KeywordType)(i + 1000000)});
                }
                
                auto start = high_resolution_clock::now();
                user.synchronize_exp9(server);
                auto end = high_resolution_clock::now();

                cout << n_ops << ",With_Snapshot," << duration<double, milli>(end - start).count() << endl;
            }
        }
    }
    return 0;
}