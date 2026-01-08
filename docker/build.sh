#!/bin/bash
# Quick Docker build and run script

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"

echo "=== Building Heap Allocator Docker Image ==="
docker build -t Heap:latest -f "$SCRIPT_DIR/Dockerfile" "$PROJECT_DIR"

echo ""
echo "=== Build Complete ==="
echo ""
echo "Run commands:"
echo "  docker run Heap:latest test      # Run tests"
echo "  docker run Heap:latest bench     # Run benchmarks"
echo "  docker run Heap:latest bandit    # Test bandit policy"
echo "  docker run Heap:latest compare   # Compare policies"
echo ""
echo "With output volume:"
echo "  docker run -v \$(pwd)/output:/output Heap:latest bench"
echo ""
echo "Or use docker-compose:"
echo "  cd docker && docker-compose up"
