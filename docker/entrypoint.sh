#!/bin/bash
set -e

cd /allocator/build

case "$1" in
    test)
        echo "=== Running Correctness Tests ==="
        ./test_basic
        ;;
    bench)
        echo "=== Running Benchmarks ==="
        ./bench_frag all
        echo ""
        echo "Stats saved to: $AG_STATS_FILE"
        ;;
    bandit)
        echo "=== Running Bandit Policy Test ==="
        echo "--- Heuristic Policy ---"
        ./test_bandit ${2:-10}
        echo ""
        echo "--- Bandit Policy ---"
        AG_POLICY=bandit ./test_bandit ${2:-10}
        ;;
    compare)
        echo "=== Comparing Policies ==="
        echo ""
        echo "--- Heuristic Policy Benchmark ---"
        AG_STATS_FILE=/output/stats_heuristic.json ./bench_frag all
        echo ""
        echo "--- Bandit Policy Benchmark ---"
        AG_POLICY=bandit AG_STATS_FILE=/output/stats_bandit.json ./bench_frag all
        echo ""
        echo "Results saved to /output/"
        ls -la /output/
        ;;
    preload)
        shift
        echo "=== Running with LD_PRELOAD ==="
        LD_PRELOAD=/allocator/build/libantigravity_alloc.so "$@"
        ;;
    shell)
        exec /bin/bash
        ;;
    *)
        echo "Antigravity Allocator Docker Container"
        echo ""
        echo "Usage: docker run antigravity:latest [command]"
        echo ""
        echo "Commands:"
        echo "  test     - Run correctness tests"
        echo "  bench    - Run fragmentation benchmarks (default)"
        echo "  bandit   - Compare heuristic vs bandit policy"
        echo "  compare  - Full comparison with stats output"
        echo "  preload  - Run a command with LD_PRELOAD"
        echo "  shell    - Start interactive shell"
        echo ""
        echo "Examples:"
        echo "  docker run -v \$(pwd)/output:/output antigravity:latest bench"
        echo "  docker run antigravity:latest bandit 20"
        echo "  docker run antigravity:latest preload ls -la"
        ;;
esac
