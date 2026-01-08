# Heap Allocator

A LLAMA-inspired lifetime-aware heap allocator that reduces memory fragmentation by preventing lifetime mixing — short-lived objects pack together and die together, while long-lived objects don't get "peppered" into the same pages.

## Features

- **Multi-region allocator**: Small (slab), Medium (free lists), Large (mmap)
- **Lifetime-aware 2D arenas**: Allocations organized by `(lifetime_class × size_class)`
- **Online learning policy**: Thompson Sampling bandit that learns allocation patterns
- **LD_PRELOAD compatible**: Drop-in replacement for malloc/free
- **Telemetry**: JSON stats export for fragmentation analysis

## Quick Start

### Build
```bash
mkdir build && cd build
cmake ..
make
```

### Run with your program
```bash
LD_PRELOAD=./build/libantigravity_alloc.so ./your_program
```

### Run tests
```bash
./build/test_basic    # Correctness tests
./build/bench_frag    # Fragmentation benchmarks
./build/test_bandit   # Bandit policy demonstration
```

## Configuration

| Environment Variable | Description | Default |
|---------------------|-------------|---------|
| `AG_POLICY` | `heuristic` or `bandit` | `heuristic` |
| `AG_FORCE_LT` | Force lifetime: `short`, `medium`, `long` | (auto) |
| `AG_STATS_FILE` | Path to save JSON stats | `/tmp/ag_stats.json` |
| `AG_ALLOC_LOG` | Log every N allocations | (disabled) |

### Example
```bash
AG_POLICY=bandit LD_PRELOAD=./build/libantigravity_alloc.so ./my_server
cat /tmp/ag_stats.json
```

## Docker

```bash
# Build
cd docker && ./build.sh

# Run benchmarks
docker run antigravity:latest bench

# Compare policies
docker run -v $(pwd)/output:/output antigravity:latest compare

# Interactive
docker run -it antigravity:latest shell
```

## Architecture

```
malloc/free calls
       │
       ▼
┌─────────────────────────┐
│     Interposer          │  ← LD_PRELOAD hooks
└─────────────────────────┘
       │
       ▼
┌─────────────────────────┐
│   Lifetime Policy       │  ← Heuristic or Bandit
└─────────────────────────┘
       │
       ▼
┌─────────────────────────┐
│  Multi-Region Allocator │
│  ├─ Small: Slab bins    │
│  ├─ Medium: Free lists  │
│  └─ Large: Direct mmap  │
└─────────────────────────┘
```

## Project Structure

```
├── include/
│   └── ag_alloc.h          # Public API
├── src/
│   ├── alloc/
│   │   ├── interposer.c    # malloc/free hooks
│   │   ├── regions.c       # Small/medium/large allocators
│   │   └── page_manager.c  # Page-level management
│   ├── policy/
│   │   ├── heuristic.c     # Size-based heuristic
│   │   └── bandit.c        # Thompson Sampling learner
│   └── telemetry/
│       └── stats.c         # JSON stats export
├── tests/
│   ├── test_basic.c        # Correctness tests
│   └── test_bandit.c       # Policy comparison
├── docker/
│   ├── Dockerfile
│   └── docker-compose.yml
└── CMakeLists.txt
```

## References

- [LLAMA: A Learned Lifetime-Aware Memory Allocator](https://research.google/pubs/pub50370/) - Google Research
- [Mesh: Compacting Memory Management for C/C++ Applications](https://github.com/plasma-umass/Mesh) - UMass

## License

MIT
