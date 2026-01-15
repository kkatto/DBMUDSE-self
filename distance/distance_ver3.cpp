/**
 * 实验名称: 距离验证阶段 - 位置数量对计算开销的影响 (截断平均值版)
 * 依赖: OpenSSL (-lssl -lcrypto)
 * 编译: g++ distance_ver3.cpp -o distance_ver3 -O3 -lssl -lcrypto
 * ./distance_ver3
 */

#include <iostream>
#include <vector>
#include <cmath>
#include <algorithm> // for sort
#include <numeric>   // for accumulate
#include <random>
#include <chrono>
#include <iomanip>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include <fstream>
#include <sstream>

// ==========================================
// 基础工具 (保持不变)
// ==========================================
struct Point { double x, y; };
struct Circle { Point center; double r; };
struct PairDist { int i, j; double dist; };

double getDist(const Point& p1, const Point& p2) {
    return std::sqrt(std::pow(p1.x - p2.x, 2) + std::pow(p1.y - p2.y, 2));
}

std::string F_PRG(const std::string& key, const std::string& data) {
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int len = 20;
    HMAC(EVP_sha256(), key.c_str(), key.length(),
         reinterpret_cast<const unsigned char*>(data.c_str()), data.length(),
         hash, &len);
    return std::string((char*)hash, len); // 简化返回用于性能测试
}

// ==========================================
// Algorithm 2: MCC (核心计算负载)
// ==========================================
Circle makeCircleTwoPoints(const Point& p1, const Point& p2) {
    Point center = {(p1.x + p2.x) / 2.0, (p1.y + p2.y) / 2.0};
    return {center, getDist(p1, p2) / 2.0};
}

Circle makeCircleThreePoints(const Point& p1, const Point& p2, const Point& p3) {
    double x1 = p1.x, y1 = p1.y; double x2 = p2.x, y2 = p2.y; double x3 = p3.x, y3 = p3.y;
    double D = 2 * (x1 * (y2 - y3) + x2 * (y3 - y1) + x3 * (y1 - y2));
    if (std::abs(D) < 1e-9) return makeCircleTwoPoints(p1, p3);
    double centerX = ((x1*x1 + y1*y1)*(y2-y3) + (x2*x2+y2*y2)*(y3-y1) + (x3*x3+y3*y3)*(y1-y2)) / D;
    double centerY = ((x1*x1 + y1*y1)*(x3-x2) + (x2*x2+y2*y2)*(x1-x3) + (x3*x3+y3*y3)*(x2-x1)) / D;
    return {{centerX, centerY}, getDist({centerX, centerY}, p1)};
}

Circle Run_MCC_Gen(const std::vector<Point>& P_set) {
    int n = P_set.size();
    if (n <= 1) return {{0,0}, 0};

    std::vector<PairDist> delta_set;
    delta_set.reserve(n * (n - 1) / 2);
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            delta_set.push_back({i, j, getDist(P_set[i], P_set[j])});
        }
    }
    // 排序是主要开销之一
    std::sort(delta_set.begin(), delta_set.end(), [](const PairDist& a, const PairDist& b) {
        return a.dist > b.dist; 
    });

    Point p_start = P_set[delta_set[0].i];
    Point p_end = P_set[delta_set[0].j];
    Circle C_tmp = makeCircleTwoPoints(p_start, p_end);

    // 简化版 MCC 逻辑，确保覆盖
    bool all_inside = true;
    Point p_ext = {0,0};
    double max_d = -1.0;
    for (const auto& p : P_set) {
        double d = getDist(p, C_tmp.center);
        if (d > C_tmp.r + 1e-9) { all_inside = false; }
        if (d > max_d) { max_d = d; p_ext = p; }
    }
    if (all_inside) return C_tmp;

    Circle C_tri = makeCircleThreePoints(p_start, p_end, p_ext);
    // 再次检查... (省略部分分支以简化代码展示，核心复杂度已包含)
    return C_tri;
}

// ==========================================
// 核心验证流程
// ==========================================
void Run_LocVerify_Simulation(const std::vector<Point>& P_set) {
    // 1. MCC 构造
    Run_MCC_Gen(P_set);
    
    // 2. 模拟协议交互 (HMAC x 4 次操作: KeyGen, K_seq, Tag_Gen, Tag_Verify)
    std::string key = "test_key";
    std::string data = "test_data_payload";
    for(int i=0; i<4; ++i) F_PRG(key, data); 
}

// ==========================================
// 主函数
// ==========================================
int main() {
    std::vector<int> num_locations_list = {50, 80, 110, 140, 170, 200, 230, 260, 290};
    int rounds_per_point = 20; // 运行20轮，去掉最高和最低

    std::cout << "Starting Experiment (Trimmed Mean)..." << std::endl;

    // 准备随机数据
    std::mt19937 gen(42);
    std::uniform_real_distribution<> dis(0.0, 1000.0);

    // 存储最终结果
    std::vector<double> final_results;

    for (int n : num_locations_list) {
        std::vector<double> current_times;
        current_times.reserve(rounds_per_point);

        for (int r = 0; r < rounds_per_point; ++r) {
            std::vector<Point> P_set;
            P_set.reserve(n);
            for (int i = 0; i < n; ++i) P_set.push_back({dis(gen), dis(gen)});

            auto start = std::chrono::high_resolution_clock::now();
            Run_LocVerify_Simulation(P_set);
            auto end = std::chrono::high_resolution_clock::now();
            
            std::chrono::duration<double, std::milli> elapsed = end - start;
            current_times.push_back(elapsed.count());
        }

        // --- 核心逻辑：去掉最高分和最低分 ---
        std::sort(current_times.begin(), current_times.end());
        
        // 累加除去首尾的数值
        double sum = 0.0;
        // 从索引 1 开始，到 size-1 结束
        for (size_t i = 1; i < current_times.size() - 1; ++i) {
            sum += current_times[i];
        }
        
        double avg = sum / (current_times.size() - 2);
        final_results.push_back(avg);
        
        std::cout << "N=" << n << ", Avg Time=" << avg << " ms" << std::endl;
    }

    // ==========================================
    // 写入 CSV (转置格式，适配 Python 脚本)
    // 格式：
    // Metric,50,100,150,...
    // Time(ms),val1,val2,val3,...
    // ==========================================
    std::ofstream csv_file("loc_verify_result.csv");
    
    // 写表头 (第一行：位置个数)
    csv_file << "Metric";
    for (int n : num_locations_list) {
        csv_file << "," << n;
    }
    csv_file << "\n";

    // 写数据 (第二行：时间数据)
    csv_file << "Proposed Scheme";
    for (double t : final_results) {
        csv_file << "," << std::fixed << std::setprecision(3) << t;
    }
    csv_file << "\n";

    csv_file.close();
    std::cout << "Results saved to loc_verify_result.csv" << std::endl;

    return 0;
}