/*
 * heuristic.c - Simple size-based heuristic policy (baseline)
 *
 * This provides a fallback policy that doesn't require any learning.
 * Based on the observation that:
 * - Very small allocations tend to be short-lived (stack-like behavior)
 * - Very large allocations tend to be long-lived (major data structures)
 * - Medium sizes are unpredictable
 */

#include "heuristic.h"

/* Thresholds for heuristic classification */
#define HEURISTIC_SMALL_THRESHOLD 256   /* <= 256 bytes -> SHORT */
#define HEURISTIC_LARGE_THRESHOLD 65536 /* >= 64KB -> LONG */

void heuristic_init(void) { /* Nothing to initialize for heuristic */ }

ag_lifetime_t heuristic_predict(ag_features_t *features) {
  size_t size = features->size;

  if (size <= HEURISTIC_SMALL_THRESHOLD) {
    return AG_LT_SHORT;
  } else if (size >= HEURISTIC_LARGE_THRESHOLD) {
    return AG_LT_LONG;
  } else {
    return AG_LT_MEDIUM;
  }
}
