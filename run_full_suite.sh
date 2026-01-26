#!/bin/bash

# 遇到错误立即停止
set -e

echo "========================================"
echo "   uSE_opt (Scheme 2) Benchmark Suite   "
echo "========================================"

# =========================================================
# 性能优化配置 (Performance Tuning - 针对 4 核 CPU)
# =========================================================

# 1. 指定核心数
CORE_COUNT=4

# 2. 环境变量配置
export OMP_NUM_THREADS=$CORE_COUNT  # 限制线程数等于核心数
export OMP_PROC_BIND=true           # 防止线程在核心间漂移
export OMP_PLACES=cores             # 绑定到物理核
export OMP_WAIT_POLICY=active       # 短任务忙等待，减少调度开销

echo ">>> [System Config] Cores: $CORE_COUNT | OMP Threads: $OMP_NUM_THREADS | Binding: $OMP_PROC_BIND"

# =========================================================
# 构建与清理
# =========================================================

echo "[*] Cleaning previous build artifacts..."
rm -rf build  # 删除旧build目录
mkdir -p build

# 1. 构建项目
echo "[*] Building Project..."
cd build

# 建议加上 Release 模式以开启 -O3 优化，这也是 Benchmark 的标准做法
cmake -DCMAKE_BUILD_TYPE=Release .. 
make -j${CORE_COUNT}
cd ..

EXECUTABLE="./build/dbmudse_benchmark"
if [ ! -f "$EXECUTABLE" ]; then
    echo "Error: Executable not found at $EXECUTABLE"
    exit 1
fi

echo "[*] Build Success!"
echo "========================================"

# =========================================================
# 定义运行指令 (绑定 CPU 0-3)
# =========================================================

# 使用 taskset -c 0-3 强制绑定进程到前4个核
RUN_CMD="taskset -c 0-3 $EXECUTABLE"

echo ">>> Starting Benchmarks using: $RUN_CMD"

# 定义结果输出目录
OUTPUT_DIR="results_scheme2"
mkdir -p $OUTPUT_DIR

# 2. 运行实验 (已替换为 $RUN_CMD)

# # Exp 1: 联合查询效率
# echo "[1/6] Running Dimension & Multi-keyword Test..."
# $RUN_CMD dim_multi > "${OUTPUT_DIR}/1_dimension_multi.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/1_dimension_multi.csv"

# # Exp 2: 主导效应
# echo "[2/6] Running Dominance Effect Test..."
# $RUN_CMD dom_multi > "${OUTPUT_DIR}/2_dominance_multi.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/2_dominance_multi.csv"

# # Exp 3: 增删延迟
# echo "[3/6] Running Update Latency Test..."
# $RUN_CMD upd_comp > "${OUTPUT_DIR}/3_update_latency.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/3_update_latency.csv"

# # Exp 4: 鲁棒性 - 重复插入
# echo "[4/6] Running Robustness (Dup Insert) Test..."
# $RUN_CMD rob_dup > "${OUTPUT_DIR}/4_rob_reinsertion.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/4_rob_reinsertion.csv"

# # Exp 5: 鲁棒性 - 无效删除
# echo "[5/6] Running Robustness (Inv Delete) Test..."
# $RUN_CMD rob_inv > "${OUTPUT_DIR}/5_rob_invalid_del.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/5_rob_invalid_del.csv"

# # Exp 6: 效率 - 有效删除
# echo "[6/6] Running Valid Deletion Impact Test..."
# $RUN_CMD rob_val > "${OUTPUT_DIR}/6_efficiency_valid_del.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/6_efficiency_valid_del.csv"

# Exp 7: 效率 - 快照的阈值上传
echo "[7.1/7] Running TAU_LIMIT Impact Test..."
$RUN_CMD tau_test_upload > "${OUTPUT_DIR}/7.1_efficiency_tau_limit_upload.csv"
echo "      -> Saved to ${OUTPUT_DIR}/7.1_efficiency_tau_limit_upload.csv"

# Exp 7: 效率 - 快照的阈值下载
echo "[7.2/7] Running TAU_LIMIT Impact Test..."
$RUN_CMD tau_test_download > "${OUTPUT_DIR}/7.2_efficiency_tau_limit_download.csv"
echo "      -> Saved to ${OUTPUT_DIR}/7.2_efficiency_tau_limit_download.csv"

# # Exp 8: 效率 - 多用户授权扩展性
# echo "[8/8] Running share_scale Impact Test..."
# $RUN_CMD share_scale > "${OUTPUT_DIR}/8_efficiency_share_scale.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/8_efficiency_share_scale.csv"

# # Exp 9: 效率 - 用户状态同步效率测试
# echo "[9/9] Running sync_eff Impact Test..."
# $RUN_CMD sync_eff > "${OUTPUT_DIR}/9_efficiency_sync_eff.csv"
# echo "      -> Saved to ${OUTPUT_DIR}/9_efficiency_sync_eff.csv"

echo "========================================"
echo "   All Benchmarks Completed Successfully!   "
echo "   Results are in '${OUTPUT_DIR}/' directory."
echo "========================================"