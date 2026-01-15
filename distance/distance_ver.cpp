/**
 * 实验名称: 距离验证阶段 - 位置数量对计算开销的影响
 * 依赖库: OpenSSL (-lssl -lcrypto)
 */

 /**
  * g++ distance_ver.cpp -o distance_ver -O3 -lssl -lcrypto
  * ./distance_ver
  */
#include <iostream>
#include <vector>
#include <cmath>
#include <algorithm>
#include <random>
#include <chrono>
#include <iomanip>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include <cstring>

// ==========================================
// 基础数据结构与工具函数
// ==========================================

struct Point {
    double x, y;
};

struct Circle {
    Point center;
    double r;
};

struct PairDist {
    int i, j;
    double dist;
};

// 计算两点欧几里得距离
double getDist(const Point& p1, const Point& p2) {
    return std::sqrt(std::pow(p1.x - p2.x, 2) + std::pow(p1.y - p2.y, 2));
}

// 伪随机生成器 F_PRG (使用 HMAC-SHA256)
std::string HMAC_SHA256(const std::string& key, const std::string& data) {
    unsigned char* result;
    unsigned int len = 20;
    unsigned char hash[EVP_MAX_MD_SIZE];

    HMAC(EVP_sha256(), key.c_str(), key.length(),
         reinterpret_cast<const unsigned char*>(data.c_str()), data.length(),
         hash, &len);

    // 转为十六进制字符串方便调试或传输
    std::stringstream ss;
    for (unsigned int i = 0; i < len; i++) {
        ss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
    }
    return ss.str();
}

// ==========================================
// Algorithm 2: Minimum Covering Circle (MCC) - 启发式实现
// ==========================================

// 两点定圆
Circle makeCircleTwoPoints(const Point& p1, const Point& p2) {
    Point center = {(p1.x + p2.x) / 2.0, (p1.y + p2.y) / 2.0};
    return {center, getDist(p1, p2) / 2.0};
}

// 三点定圆 (外心)
Circle makeCircleThreePoints(const Point& p1, const Point& p2, const Point& p3) {
    double x1 = p1.x, y1 = p1.y;
    double x2 = p2.x, y2 = p2.y;
    double x3 = p3.x, y3 = p3.y;

    double D = 2 * (x1 * (y2 - y3) + x2 * (y3 - y1) + x3 * (y1 - y2));
    if (std::abs(D) < 1e-9) { 
        // 共线情况处理，取最大直径，这里简化处理，回退到两点圆
        return makeCircleTwoPoints(p1, p3); 
    }
    
    double centerX = ((x1*x1 + y1*y1) * (y2 - y3) + (x2*x2 + y2*y2) * (y3 - y1) + (x3*x3 + y3*y3) * (y1 - y2)) / D;
    double centerY = ((x1*x1 + y1*y1) * (x3 - x2) + (x2*x2 + y2*y2) * (x1 - x3) + (x3*x3 + y3*y3) * (x2 - x1)) / D;
    
    Point center = {centerX, centerY};
    return {center, getDist(center, p1)};
}

// 核心 MCC 算法
Circle Run_MCC_Gen(const std::vector<Point>& P_set) {
    int n = P_set.size();
    if (n == 0) return {{0,0}, 0};
    if (n == 1) return {P_set[0], 0};

    // 1-7: 计算所有点对距离
    std::vector<PairDist> delta_set;
    delta_set.reserve(n * (n - 1) / 2);
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            delta_set.push_back({i, j, getDist(P_set[i], P_set[j])});
        }
    }

    // 8: 排序并选择最大距离对
    std::sort(delta_set.begin(), delta_set.end(), [](const PairDist& a, const PairDist& b) {
        return a.dist > b.dist; // 降序
    });

    Point p_start = P_set[delta_set[0].i];
    Point p_end = P_set[delta_set[0].j];

    // 9: 初始圆
    Circle C_tmp = makeCircleTwoPoints(p_start, p_end);

    // 10: 检查覆盖
    bool all_inside = true;
    Point p_ext = {0,0};
    double max_dist_to_center = -1.0;

    for (const auto& p : P_set) {
        double d = getDist(p, C_tmp.center);
        if (d > C_tmp.r + 1e-9) {
            all_inside = false;
        }
        if (d > max_dist_to_center) {
            max_dist_to_center = d;
            p_ext = p; // 13: 找到最远点
        }
    }

    if (all_inside) return C_tmp; // 11

    // 14: 三点圆
    Circle C_tri = makeCircleThreePoints(p_start, p_end, p_ext);

    // 15: 再次检查覆盖
    all_inside = true;
    Point p_far = {0,0};
    max_dist_to_center = -1.0;

    for (const auto& p : P_set) {
        double d = getDist(p, C_tri.center);
        if (d > C_tri.r + 1e-9) {
            all_inside = false;
        }
        if (d > max_dist_to_center) {
            max_dist_to_center = d;
            p_far = p; // 18: Find p_far
        }
    }

    if (all_inside) return C_tri; // 16

    // 19: 两个候选圆取最小
    Circle c1 = makeCircleThreePoints(p_ext, p_far, p_start);
    Circle c2 = makeCircleThreePoints(p_ext, p_far, p_end);

    // 20: 返回较小的
    return (c1.r < c2.r) ? c1 : c2;
}

// ==========================================
// Algorithm 3: Location Verification Exec
// ==========================================

bool Run_LocVerify(const std::vector<Point>& P_set, Point p_loc, double R_max) {
    // 1: 构造边界 (这是性能瓶颈所在)
    Circle C = Run_MCC_Gen(P_set);

    // 2: V 计算距离
    double D_center = getDist(p_loc, C.center);
    
    // 如果声明位置本身就在圆外太远，直接拒绝 (简单约束示例)
    if (D_center > C.r) {
        // 在实际论文中这里可能有更复杂的几何约束逻辑
        // 此处仅做计算演示
    }

    // --- 模拟协议交互 (计算密集部分) ---
    
    // 4: V 生成临时密钥和 Nonce
    std::string K_ephemeral = "SessionKey_V_Gen"; // 模拟生成
    std::string X_nonce = "Nonce_String_X";       // 模拟生成
    std::string N_seq = "Nonce_Seq_123";          // 模拟物理层提取的 Nonce

    // 6: P 识别序列 seq (假设 seq=1)
    std::string seq = "1";
    std::string S_id = "Session_ID_001";
    std::string L_claim = std::to_string(p_loc.x) + "," + std::to_string(p_loc.y);

    // 7: P 计算索引键 K_seq = HMAC(X, N)
    std::string K_seq = HMAC_SHA256(X_nonce, N_seq);

    // 8: P 计算认证标签 sigma = HMAC(K_seq, (Sid, L, seq, N))
    std::string payload = S_id + L_claim + seq + N_seq;
    std::string sigma_auth = HMAC_SHA256(K_seq, payload);

    // 10: V 导出期望密钥 (计算量相同)
    std::string K_prime_seq = HMAC_SHA256(X_nonce, N_seq);
    
    // 11: V 验证标签
    std::string sigma_prime = HMAC_SHA256(K_prime_seq, payload);

    // 12: 比较
    bool auth_pass = (sigma_auth == sigma_prime);
    bool dist_pass = (D_center <= R_max + C.r); // 宽松约束示例

    return auth_pass && dist_pass;
}

// ==========================================
// 实验控制台
// ==========================================

void run_experiment() {
    std::cout << "Starting Experiment: Impact of Location Quantity on Verification Overhead" << std::endl;
    std::cout << "-----------------------------------------------------------------------" << std::endl;
    std::cout << std::setw(10) << "Num_Locs" << std::setw(20) << "Avg_Time(ms)" << std::endl;
    std::cout << "-----------------------------------------------------------------------" << std::endl;

    // 定义位置数量的梯度
    std::vector<int> num_locations_list = {50, 100, 150, 200, 250, 300, 350, 400};
    
    // 随机数生成器
    std::mt19937 gen(42); // 固定种子保证可复现
    std::uniform_real_distribution<> dis(0.0, 1000.0);

    int test_rounds = 50; // 每组测试运行次数取平均

    for (int n : num_locations_list) {
        double total_duration = 0;

        for (int r = 0; r < test_rounds; ++r) {
            // 生成随机位置集合
            std::vector<Point> P_set;
            for (int i = 0; i < n; ++i) {
                P_set.push_back({dis(gen), dis(gen)});
            }
            
            Point p_loc = {500.0, 500.0}; // 假设的声明位置
            double R_max = 200.0;

            // 计时开始
            auto start = std::chrono::high_resolution_clock::now();

            // 执行完整的距离验证逻辑 (包含 MCC 生成 + HMAC 验证)
            Run_LocVerify(P_set, p_loc, R_max);

            // 计时结束
            auto end = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double, std::milli> duration = end - start;
            total_duration += duration.count();
        }

        std::cout << std::setw(10) << n 
                  << std::setw(20) << (total_duration / test_rounds) << std::endl;
    }
}

int main() {
    run_experiment();
    return 0;
}