#!/bin/bash

set -e

echo "=== Antigravity Allocator Benchmark Suite ==="
echo ""

BUILD_DIR="build"
OUT_DIR="${OUT_DIR:-/tmp/ag_results}"

mkdir -p "$OUT_DIR"

# Run basic tests first
echo "Running correctness tests..."
./$BUILD_DIR/test_basic

echo ""
echo "---"

# Run benchmarks with glibc (baseline)
echo "Running benchmarks with glibc (baseline)..."
./$BUILD_DIR/bench_frag all
mv /tmp/ag_bench_stats.json "$OUT_DIR/stats_glibc.json" 2>/dev/null || true

# Run benchmarks with our allocator + heuristic policy
echo ""
echo "Running benchmarks with antigravity (heuristic)..."
AG_STATS_FILE="$OUT_DIR/stats_heuristic.json" \
    LD_PRELOAD=./$BUILD_DIR/libantigravity_alloc.so \
    ./$BUILD_DIR/bench_frag all

# Run benchmarks with our allocator + bandit policy
echo ""
echo "Running benchmarks with antigravity (bandit)..."
AG_POLICY=bandit \
AG_STATS_FILE="$OUT_DIR/stats_bandit.json" \
    LD_PRELOAD=./$BUILD_DIR/libantigravity_alloc.so \
    ./$BUILD_DIR/bench_frag all

echo ""
echo "=== Results saved to $OUT_DIR ==="
ls -la "$OUT_DIR"
