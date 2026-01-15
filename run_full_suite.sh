#!/bin/bash

# 遇到错误立即停止
set -e

echo "========================================"
echo "   uSE_opt (Scheme 2) Benchmark Suite   "
echo "========================================"

# === 修复核心：清理旧构建目录（解决CMake缓存问题） ===
echo "[*] Cleaning previous build artifacts..."
rm -rf build  # 删除旧build目录（关键！）
mkdir -p build

# 1. 构建项目
echo "[*] Building Project..."
mkdir -p build
cd build
cmake ..
make -j4
cd ..

echo "[*] Build Success! Executable created at ./build/dbmudse_benchmark"
echo "========================================"

# 定义结果输出目录
OUTPUT_DIR="results_scheme2"
mkdir -p $OUTPUT_DIR

# 2. 运行实验

# Exp 1: 联合查询效率 (Dimension vs Multi-keyword)
echo "[1/6] Running Dimension & Multi-keyword Test..."
./build/dbmudse_benchmark dim_multi > "${OUTPUT_DIR}/1_dimension_multi.csv"
echo "      -> Saved to ${OUTPUT_DIR}/1_dimension_multi.csv"

# Exp 2: 主导效应 (Dominance / Selectivity)
echo "[2/6] Running Dominance Effect Test..."
./build/dbmudse_benchmark dom_multi > "${OUTPUT_DIR}/2_dominance_multi.csv"
echo "      -> Saved to ${OUTPUT_DIR}/2_dominance_multi.csv"

# Exp 3: 增删延迟 (Update Latency)
echo "[3/6] Running Update Latency Test..."
./build/dbmudse_benchmark upd_comp > "${OUTPUT_DIR}/3_update_latency.csv"
echo "      -> Saved to ${OUTPUT_DIR}/3_update_latency.csv"

# Exp 4: 鲁棒性 - 重复插入 (Robustness: Duplicate Insertion)
echo "[4/6] Running Robustness (Dup Insert) Test..."
./build/dbmudse_benchmark rob_dup > "${OUTPUT_DIR}/4_rob_reinsertion.csv"
echo "      -> Saved to ${OUTPUT_DIR}/4_rob_reinsertion.csv"

# Exp 5: 鲁棒性 - 无效删除 (Robustness: Invalid Deletion)
echo "[5/6] Running Robustness (Inv Delete) Test..."
./build/dbmudse_benchmark rob_inv > "${OUTPUT_DIR}/5_rob_invalid_del.csv"
echo "      -> Saved to ${OUTPUT_DIR}/5_rob_invalid_del.csv"

# Exp 6: 效率 - 有效删除 (Efficiency: Valid Deletion)
echo "[6/6] Running Valid Deletion Impact Test..."
./build/dbmudse_benchmark rob_val > "${OUTPUT_DIR}/6_efficiency_valid_del.csv"
echo "      -> Saved to ${OUTPUT_DIR}/6_efficiency_valid_del.csv"

echo "========================================"
echo "   All Benchmarks Completed Successfully!   "
echo "   Results are in '${OUTPUT_DIR}/' directory."
echo "========================================"