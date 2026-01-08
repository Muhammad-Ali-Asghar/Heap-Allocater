/*
 * bench_frag.c - Fragmentation benchmark
 *
 * Creates various allocation patterns designed to stress fragmentation:
 * 1. Churn: Many short-lived allocations with occasional long-lived ones
 * 2. Larson-style: Phases that create holes in memory
 * 3. Mixed: Combination of sizes and lifetimes
 */

#include "ag_alloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

/* ============================================================================
 * Timing Utilities
 * ============================================================================
 */

static double now_ms(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

/* ============================================================================
 * Benchmark: Churn Pattern
 * ============================================================================
 *
 * Simulates a server workload with many short-lived request objects
 * and occasional long-lived cache entries.
 */

typedef struct {
  void *ptr;
  int is_long_lived;
} churn_obj_t;

#define CHURN_OBJECTS 10000
#define CHURN_ITERATIONS 50000

void bench_churn(void) {
  printf("\n=== Churn Benchmark ===\n");
  printf("Simulating %d iterations with %d object slots\n", CHURN_ITERATIONS,
         CHURN_OBJECTS);

  churn_obj_t objects[CHURN_OBJECTS] = {0};
  srand(42);

  double start = now_ms();

  int short_allocs = 0, long_allocs = 0;
  int short_frees = 0, long_frees = 0;

  for (int i = 0; i < CHURN_ITERATIONS; i++) {
    int idx = rand() % CHURN_OBJECTS;

    if (objects[idx].ptr) {
      /* Free existing object */
      if (objects[idx].is_long_lived) {
        long_frees++;
      } else {
        short_frees++;
      }
      free(objects[idx].ptr);
      objects[idx].ptr = NULL;
    } else {
      /* Allocate new object */
      /* 90% short-lived (small), 10% long-lived (larger) */
      int is_long = (rand() % 10) == 0;
      size_t size = is_long ? (4096 + rand() % 4096) : (16 + rand() % 256);

      objects[idx].ptr = malloc(size);
      objects[idx].is_long_lived = is_long;

      if (objects[idx].ptr) {
        memset(objects[idx].ptr, is_long ? 0xAA : 0xBB, size);
      }

      if (is_long)
        long_allocs++;
      else
        short_allocs++;
    }
  }

  double elapsed = now_ms() - start;

  /* Cleanup */
  for (int i = 0; i < CHURN_OBJECTS; i++) {
    if (objects[i].ptr)
      free(objects[i].ptr);
  }

  printf("Time: %.2f ms\n", elapsed);
  printf("Short-lived: %d allocs, %d frees\n", short_allocs, short_frees);
  printf("Long-lived: %d allocs, %d frees\n", long_allocs, long_frees);
  printf("Ops/sec: %.0f\n", CHURN_ITERATIONS / (elapsed / 1000.0));
}

/* ============================================================================
 * Benchmark: Larson-style (Phase-based holes)
 * ============================================================================
 *
 * Allocates in phases, then frees alternating objects to create holes.
 */

#define LARSON_OBJECTS_PER_PHASE 1000
#define LARSON_PHASES 10

void bench_larson(void) {
  printf("\n=== Larson-style Hole Creation ===\n");
  printf("Running %d phases with %d objects each\n", LARSON_PHASES,
         LARSON_OBJECTS_PER_PHASE);

  void **all_ptrs =
      malloc(LARSON_PHASES * LARSON_OBJECTS_PER_PHASE * sizeof(void *));
  int total = 0;

  double start = now_ms();

  for (int phase = 0; phase < LARSON_PHASES; phase++) {
    /* Allocate phase */
    size_t size = 128 + (phase * 64); /* Increasing sizes per phase */

    for (int i = 0; i < LARSON_OBJECTS_PER_PHASE; i++) {
      all_ptrs[total] = malloc(size);
      if (all_ptrs[total]) {
        memset(all_ptrs[total], phase, size);
      }
      total++;
    }

    /* Free alternating to create holes */
    int phase_start = phase * LARSON_OBJECTS_PER_PHASE;
    for (int i = 0; i < LARSON_OBJECTS_PER_PHASE; i += 2) {
      free(all_ptrs[phase_start + i]);
      all_ptrs[phase_start + i] = NULL;
    }
  }

  double elapsed = now_ms() - start;

  /* Count remaining live objects */
  int live = 0;
  for (int i = 0; i < total; i++) {
    if (all_ptrs[i]) {
      live++;
      free(all_ptrs[i]);
    }
  }

  free(all_ptrs);

  printf("Time: %.2f ms\n", elapsed);
  printf("Total objects created: %d\n", total);
  printf("Objects left after hole creation: %d\n", live);
}

/* ============================================================================
 * Benchmark: Mixed Sizes
 * ============================================================================
 */

#define MIXED_ITERATIONS 20000

void bench_mixed(void) {
  printf("\n=== Mixed Size Benchmark ===\n");

  void *ptrs[MIXED_ITERATIONS] = {0};

  /* Size distribution mimicking real workloads */
  size_t sizes[] = {8,    16,   32,   64,   128,   256,   512,
                    1024, 2048, 4096, 8192, 16384, 32768, 65536};
  int weights[] = {20, 15, 15, 10, 10, 8, 6, 5, 4, 3, 2, 1, 1, 0};
  int weight_sum = 0;
  for (int i = 0; i < 14; i++)
    weight_sum += weights[i];

  srand(12345);
  double start = now_ms();

  /* Allocate with weighted distribution */
  for (int i = 0; i < MIXED_ITERATIONS; i++) {
    int r = rand() % weight_sum;
    int idx = 0;
    int acc = 0;
    for (int j = 0; j < 14; j++) {
      acc += weights[j];
      if (r < acc) {
        idx = j;
        break;
      }
    }

    ptrs[i] = malloc(sizes[idx]);
    if (ptrs[i]) {
      memset(ptrs[i], idx, sizes[idx]);
    }
  }

  /* Free in random order */
  for (int i = MIXED_ITERATIONS - 1; i >= 0; i--) {
    int j = rand() % (i + 1);
    void *tmp = ptrs[i];
    ptrs[i] = ptrs[j];
    ptrs[j] = tmp;
  }

  for (int i = 0; i < MIXED_ITERATIONS; i++) {
    if (ptrs[i])
      free(ptrs[i]);
  }

  double elapsed = now_ms() - start;

  printf("Time: %.2f ms\n", elapsed);
  printf("Allocs + Frees: %d operations\n", MIXED_ITERATIONS * 2);
  printf("Ops/sec: %.0f\n", (MIXED_ITERATIONS * 2) / (elapsed / 1000.0));
}

/* ============================================================================
 * Main
 * ============================================================================
 */

int main(int argc, char *argv[]) {
  printf("=== Antigravity Allocator Fragmentation Benchmarks ===\n");
  printf("Usage: %s [churn|larson|mixed|all]\n", argv[0]);

  const char *which = (argc > 1) ? argv[1] : "all";

  if (strcmp(which, "all") == 0 || strcmp(which, "churn") == 0) {
    bench_churn();
  }
  if (strcmp(which, "all") == 0 || strcmp(which, "larson") == 0) {
    bench_larson();
  }
  if (strcmp(which, "all") == 0 || strcmp(which, "mixed") == 0) {
    bench_mixed();
  }

  /* Print final stats */
  printf("\n=== Final Statistics ===\n");
  ag_stats_t stats;
  ag_get_stats(&stats);

  printf("Total allocations: %lu\n", stats.total_allocations);
  printf("Total frees: %lu\n", stats.total_frees);
  printf("Peak live bytes: %lu\n", stats.peak_live_bytes);
  printf("Internal fragmentation: %lu bytes\n", stats.internal_fragmentation);
  printf("Pages mapped: %lu\n", stats.pages_mapped);
  printf("Pages reclaimable: %lu\n", stats.pages_reclaimable);
  printf("Pages partially free: %lu\n", stats.pages_partially_free);
  printf("\nLifetime distribution:\n");
  printf("  Short: %lu (%.1f%%)\n", stats.allocs_by_lifetime[0],
         100.0 * stats.allocs_by_lifetime[0] /
             (stats.total_allocations > 0 ? stats.total_allocations : 1));
  printf("  Medium: %lu (%.1f%%)\n", stats.allocs_by_lifetime[1],
         100.0 * stats.allocs_by_lifetime[1] /
             (stats.total_allocations > 0 ? stats.total_allocations : 1));
  printf("  Long: %lu (%.1f%%)\n", stats.allocs_by_lifetime[2],
         100.0 * stats.allocs_by_lifetime[2] /
             (stats.total_allocations > 0 ? stats.total_allocations : 1));

  if (stats.total_predictions > 0) {
    printf("\nPolicy accuracy: %.1f%% (%lu/%lu)\n",
           100.0 * stats.correct_predictions / stats.total_predictions,
           stats.correct_predictions, stats.total_predictions);
  }

  /* Export stats */
  ag_export_stats("/tmp/ag_bench_stats.json");
  printf("\nStats exported to /tmp/ag_bench_stats.json\n");

  return 0;
}
