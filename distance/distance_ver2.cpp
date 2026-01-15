/**
 * 实验名称: 距离验证阶段 - 位置数量对计算开销的影响 (含双消息时序挑战逻辑)
 * 对应算法: Algorithm 3 (Location Verification)
 * 作者: PhD Student & Gemini Advisor
 * 编译: g++ experiment_v2.cpp -o experiment_v2 -O3 -lssl -lcrypto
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
#include <fstream>  // 用于文件输出
#include <sstream>

// ==========================================
// 基础数据结构与工具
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

// 工具：计算欧氏距离
double getDist(const Point& p1, const Point& p2) {
    return std::sqrt(std::pow(p1.x - p2.x, 2) + std::pow(p1.y - p2.y, 2));
}

// 工具：HMAC-SHA256 (作为 PRG 函数 F_PRG)
std::string F_PRG(const std::string& key, const std::string& data) {
    unsigned char* result;
    unsigned int len = 20;
    unsigned char hash[EVP_MAX_MD_SIZE];

    HMAC(EVP_sha256(), key.c_str(), key.length(),
         reinterpret_cast<const unsigned char*>(data.c_str()), data.length(),
         hash, &len);

    std::stringstream ss;
    for (unsigned int i = 0; i < len; i++) {
        ss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
    }
    return ss.str();
}

// 工具：生成指定长度的随机字节串 (模拟 Nonce/Key)
std::string generate_random_string(int length) {
    static const char alphanum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    std::string s;
    s.reserve(length);
    // 使用简单的随机填充，性能测试中重点是生成开销而非真随机性
    for (int i = 0; i < length; ++i) {
        s += alphanum[rand() % (sizeof(alphanum) - 1)];
    }
    return s;
}

// ==========================================
// Algorithm 2: MCC (保持不变，性能瓶颈点)
// ==========================================

Circle makeCircleTwoPoints(const Point& p1, const Point& p2) {
    Point center = {(p1.x + p2.x) / 2.0, (p1.y + p2.y) / 2.0};
    return {center, getDist(p1, p2) / 2.0};
}

Circle makeCircleThreePoints(const Point& p1, const Point& p2, const Point& p3) {
    double x1 = p1.x, y1 = p1.y;
    double x2 = p2.x, y2 = p2.y;
    double x3 = p3.x, y3 = p3.y;
    double D = 2 * (x1 * (y2 - y3) + x2 * (y3 - y1) + x3 * (y1 - y2));
    if (std::abs(D) < 1e-9) return makeCircleTwoPoints(p1, p3);
    
    double centerX = ((x1*x1 + y1*y1)*(y2-y3) + (x2*x2+y2*y2)*(y3-y1) + (x3*x3+y3*y3)*(y1-y2)) / D;
    double centerY = ((x1*x1 + y1*y1)*(x3-x2) + (x2*x2+y2*y2)*(x1-x3) + (x3*x3+y3*y3)*(x2-x1)) / D;
    return {{centerX, centerY}, getDist({centerX, centerY}, p1)};
}

Circle Run_MCC_Gen(const std::vector<Point>& P_set) {
    int n = P_set.size();
    if (n == 0) return {{0,0}, 0};
    if (n == 1) return {P_set[0], 0};

    std::vector<PairDist> delta_set;
    delta_set.reserve(n * (n - 1) / 2);
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            delta_set.push_back({i, j, getDist(P_set[i], P_set[j])});
        }
    }
    std::sort(delta_set.begin(), delta_set.end(), [](const PairDist& a, const PairDist& b) {
        return a.dist > b.dist; 
    });

    Point p_start = P_set[delta_set[0].i];
    Point p_end = P_set[delta_set[0].j];
    Circle C_tmp = makeCircleTwoPoints(p_start, p_end);

    bool all_inside = true;
    Point p_ext = {0,0};
    double max_d = -1.0;
    for (const auto& p : P_set) {
        double d = getDist(p, C_tmp.center);
        if (d > C_tmp.r + 1e-9) all_inside = false;
        if (d > max_d) { max_d = d; p_ext = p; }
    }
    if (all_inside) return C_tmp;

    Circle C_tri = makeCircleThreePoints(p_start, p_end, p_ext);
    all_inside = true;
    Point p_far = {0,0};
    max_d = -1.0;
    for (const auto& p : P_set) {
        double d = getDist(p, C_tri.center);
        if (d > C_tri.r + 1e-9) all_inside = false;
        if (d > max_d) { max_d = d; p_far = p; }
    }
    if (all_inside) return C_tri;

    Circle c1 = makeCircleThreePoints(p_ext, p_far, p_start);
    Circle c2 = makeCircleThreePoints(p_ext, p_far, p_end);
    return (c1.r < c2.r) ? c1 : c2;
}

// ==========================================
// Algorithm 3: 包含双消息发送逻辑的验证
// ==========================================

bool Run_LocVerify_Strict(const std::vector<Point>& P_set, Point p_loc, double R_max) {
    // Step 1: V 构造边界 (MCC 计算) - 计算密集型
    Circle C = Run_MCC_Gen(P_set);

    // Step 2: V 计算物理距离 D 和 d
    double D_center = getDist(p_loc, C.center); 
    // 假设 V 在原点，或者 V 就是 Center (根据论文语境 V 是 Verifier)
    // 这里为了模拟开销，计算一次距离即可
    double d_client_verifier = 150.0; // 模拟值

    // Step 3 (Init): P 发送 (L_claim, S_id)
    std::string L_claim = std::to_string(p_loc.x) + "," + std::to_string(p_loc.y);
    std::string s_random = generate_random_string(16);
    std::string S_id = s_random + "|" + L_claim; // Sid = (s, L)

    // Step 4 (Challenge Gen): V 生成 K 和 X，封装为 mu1, mu2
    std::string K_ephemeral = generate_random_string(32); // 256-bit key
    std::string X_nonce = generate_random_string(32);     // 随机串
    
    // 模拟 mu1 和 mu2 的封装 (逻辑上 mu1含X的一部分, mu2含另一部分或完整)
    // 在这里我们模拟这一步的数据准备开销
    std::string mu1 = "Header1|" + X_nonce + "|Padding";
    std::string mu2 = "Header2|" + K_ephemeral + "|Padding";

    // Step 5 & 6: 广播与 P 识别 seq
    // 模拟：P 随机收到 seq=0 或 seq=1 (代表先收到哪个)
    // 实际上 seq 取决于物理到达时间，但在代码逻辑中这是一个分支选择
    int seq = rand() % 2; // 0 或 1
    
    // 客户端提取对应的 X_seq 和 N_seq
    // 根据协议：K_seq = F(X_seq, N_seq)
    // 假设从 mu 中提取出的 X_part 叫 X_seq
    std::string X_seq = (seq == 0) ? X_nonce : K_ephemeral; // 简化模拟：根据顺序选择不同的随机源
    std::string N_seq = generate_random_string(16); // 模拟物理层噪声因子

    // Step 7: P 计算索引密钥 K_seq
    std::string K_seq = F_PRG(X_seq, N_seq);

    // Step 8: P 计算认证标签 sigma_auth
    // Payload = Sid || L_claim || seq || N_seq
    std::string payload = S_id + L_claim + std::to_string(seq) + N_seq;
    std::string sigma_auth = F_PRG(K_seq, payload);

    // Step 9: P 广播响应 (S_id, L, seq, sigma) -> 传输开销忽略

    // Step 10: V 验证
    // V 知道发送策略，所以 V 知道如果 P 报告 seq=0，应该用哪个 X 生成 Key
    std::string X_expected = (seq == 0) ? X_nonce : K_ephemeral;
    
    std::string K_prime_seq = F_PRG(X_expected, N_seq);
    std::string sigma_prime = F_PRG(K_prime_seq, payload);

    // Step 11 & 12: 比较与几何约束
    bool auth_pass = (sigma_auth == sigma_prime);
    bool geo_pass = (d_client_verifier <= C.r + R_max); // 示例几何约束

    return auth_pass && geo_pass;
}

// ==========================================
// 主程序与 CSV 输出
// ==========================================

int main() {
    // 1. 设置实验参数
    std::vector<int> num_locations_list = {50, 100, 150, 200, 250, 300, 350, 400};
    int rounds = 1; // 每个 N 跑 1 次
    
    std::ofstream csv_file("experiment_results.csv");
    // 写 CSV 表头
    csv_file << "位置个数";
    for(int i=1; i<=rounds; ++i) {
        csv_file << "," << i; // 生成 1,2,...,10
    }
    csv_file << ",Average\n";

    std::cout << "正在执行实验..." << std::endl;
    std::cout << "位置个数\t平均时间(ms)" << std::endl;

    // 随机引擎
    std::srand(std::time(nullptr));
    std::mt19937 gen(42);
    std::uniform_real_distribution<> dis(0.0, 1000.0);

    // 2. 循环测试
    for (int n : num_locations_list) {
        std::vector<double> round_times;
        double sum_time = 0.0;

        for (int r = 0; r < rounds; ++r) {
            // 准备数据
            std::vector<Point> P_set;
            P_set.reserve(n);
            for (int i = 0; i < n; ++i) {
                P_set.push_back({dis(gen), dis(gen)});
            }
            Point p_loc = {500.0, 500.0};
            double R_max = 200.0;

            // 计时
            auto start = std::chrono::high_resolution_clock::now();
            
            Run_LocVerify_Strict(P_set, p_loc, R_max);
            
            auto end = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double, std::milli> elapsed = end - start;
            
            round_times.push_back(elapsed.count());
            sum_time += elapsed.count();
        }

        // 3. 输出该行数据到 CSV
        csv_file << n; // 第一列：位置个数
        for (double t : round_times) {
            csv_file << "," << std::fixed << std::setprecision(3) << t;
        }
        double avg = sum_time / rounds;
        csv_file << "," << avg << "\n";

        std::cout << n << "\t\t" << avg << " ms" << std::endl;
    }

    csv_file.close();
    std::cout << "实验结束。数据已保存至 experiment_results.csv" << std::endl;

    return 0;
}