/*
 * test_bandit.c - Test program to demonstrate bandit policy learning
 *
 * This program creates allocation patterns with predictable lifetimes
 * to show how the bandit policy learns to predict them.
 */

#include "ag_alloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Simulate different allocation patterns with different lifetimes */

/* Short-lived: immediately freed (e.g., temporary buffers) */
void alloc_short_lived(int count) {
  for (int i = 0; i < count; i++) {
    void *ptr = malloc(64); /* Small, short-lived */
    memset(ptr, 'S', 64);
    free(ptr); /* Immediate free */
  }
}

/* Medium-lived: kept for a while then freed */
void alloc_medium_lived(int count) {
  void *ptrs[100];
  int idx = 0;

  for (int i = 0; i < count; i++) {
    ptrs[idx] = malloc(256); /* Medium size */
    memset(ptrs[idx], 'M', 256);
    idx++;

    if (idx >= 100) {
      /* Free all after accumulating 100 */
      for (int j = 0; j < 100; j++) {
        free(ptrs[j]);
      }
      idx = 0;
    }
  }

  /* Free remaining */
  for (int j = 0; j < idx; j++) {
    free(ptrs[j]);
  }
}

/* Long-lived: kept for the entire program duration */
void *long_lived_ptrs[50];
int long_lived_count = 0;

void alloc_long_lived(int count) {
  for (int i = 0; i < count && long_lived_count < 50; i++) {
    long_lived_ptrs[long_lived_count] = malloc(4096); /* Large, long-lived */
    memset(long_lived_ptrs[long_lived_count], 'L', 4096);
    long_lived_count++;
  }
}

void free_long_lived() {
  for (int i = 0; i < long_lived_count; i++) {
    free(long_lived_ptrs[i]);
  }
  long_lived_count = 0;
}

/* Mixed workload that repeats to allow learning */
void run_workload_phase(int phase) {
  printf("Phase %d: ", phase);

  /* Pattern: lots of short, some medium, few long */
  alloc_short_lived(500);
  alloc_medium_lived(200);
  alloc_long_lived(5);

  printf("Short=500, Medium=200, Long=5\n");
}

int main(int argc, char *argv[]) {
  int num_phases = 10;

  if (argc > 1) {
    num_phases = atoi(argv[1]);
  }

  printf("=== Bandit Policy Test ===\n");
  printf("Running %d phases of allocation patterns\n\n", num_phases);
  printf("The bandit should learn that:\n");
  printf("  - 64-byte allocations from alloc_short_lived -> SHORT lifetime\n");
  printf(
      "  - 256-byte allocations from alloc_medium_lived -> MEDIUM lifetime\n");
  printf(
      "  - 4096-byte allocations from alloc_long_lived -> LONG lifetime\n\n");

  /* Run multiple phases to allow learning */
  for (int i = 1; i <= num_phases; i++) {
    run_workload_phase(i);
  }

  /* Free long-lived allocations at the end */
  printf("\nFreeing long-lived allocations...\n");
  free_long_lived();

  /* Print final stats */
  printf("\n=== Final Statistics ===\n");
  ag_stats_t stats;
  ag_get_stats(&stats);

  printf("Total allocations: %lu\n", stats.total_allocations);
  printf("Total frees: %lu\n", stats.total_frees);
  printf("Peak live objects: %lu\n", stats.peak_live_objects);

  printf("\nLifetime distribution:\n");
  printf("  Short: %lu (%.1f%%)\n", stats.allocs_by_lifetime[0],
         100.0 * stats.allocs_by_lifetime[0] / stats.total_allocations);
  printf("  Medium: %lu (%.1f%%)\n", stats.allocs_by_lifetime[1],
         100.0 * stats.allocs_by_lifetime[1] / stats.total_allocations);
  printf("  Long: %lu (%.1f%%)\n", stats.allocs_by_lifetime[2],
         100.0 * stats.allocs_by_lifetime[2] / stats.total_allocations);

  printf("\nPolicy accuracy: %.1f%% (%lu correct / %lu total)\n",
         stats.total_predictions > 0
             ? 100.0 * stats.correct_predictions / stats.total_predictions
             : 0.0,
         stats.correct_predictions, stats.total_predictions);

  printf("\nCompare HEURISTIC vs BANDIT policy by running:\n");
  printf("  ./test_bandit 20                    # Heuristic (default)\n");
  printf("  AG_POLICY=bandit ./test_bandit 20   # Bandit learning\n");

  return 0;
}
