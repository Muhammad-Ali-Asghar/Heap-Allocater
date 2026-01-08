#ifndef AG_ALLOC_H
#define AG_ALLOC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Heap Allocator - LLAMA-inspired lifetime-aware memory allocator
 *
 * This allocator reduces fragmentation by:
 * 1. Separating allocations by lifetime class (Short/Medium/Long)
 * 2. Separating allocations by size region (Small/Medium/Large)
 * 3. Using an online learning policy to predict lifetimes
 */

/* ============================================================================
 * Lifetime Classes
 * ============================================================================
 */
typedef enum {
  AG_LT_SHORT = 0,  /* Short-lived: < 1K epochs */
  AG_LT_MEDIUM = 1, /* Medium-lived: 1K - 100K epochs */
  AG_LT_LONG = 2,   /* Long-lived: > 100K epochs */
  AG_LT_COUNT = 3
} ag_lifetime_t;

/* ============================================================================
 * Size Regions
 * ============================================================================
 */
typedef enum {
  AG_REGION_SMALL = 0,  /* <= 2048 bytes: slab allocator */
  AG_REGION_MEDIUM = 1, /* 2KB - 128KB: segregated free lists */
  AG_REGION_LARGE = 2,  /* > 128KB: direct mmap */
  AG_REGION_COUNT = 3
} ag_region_t;

/* ============================================================================
 * Size Class Definitions (for small region)
 * ============================================================================
 */
#define AG_SMALL_SIZE_CLASSES 9
static const size_t AG_SIZE_CLASSES[AG_SMALL_SIZE_CLASSES] = {
    8, 16, 32, 64, 128, 256, 512, 1024, 2048};

/* Thresholds */
#define AG_SMALL_MAX 2048
#define AG_MEDIUM_MAX (128 * 1024) /* 128KB */
#define AG_PAGE_SIZE 4096
#define AG_BLOCK_SIZE 8192 /* 8KB blocks for LLAMA-style */

/* ============================================================================
 * Statistics Structure
 * ============================================================================
 */
typedef struct {
  uint64_t total_allocations;
  uint64_t total_frees;
  uint64_t current_live_objects;
  uint64_t peak_live_objects;

  uint64_t bytes_allocated;
  uint64_t bytes_freed;
  uint64_t current_live_bytes;
  uint64_t peak_live_bytes;

  uint64_t internal_fragmentation; /* rounded - requested */
  uint64_t pages_mapped;
  uint64_t pages_reclaimable; /* fully free pages */
  uint64_t pages_partially_free;

  /* Per-lifetime stats */
  uint64_t allocs_by_lifetime[AG_LT_COUNT];
  uint64_t correct_predictions;
  uint64_t total_predictions;

  /* Per-region stats */
  uint64_t allocs_by_region[AG_REGION_COUNT];
} ag_stats_t;

/* ============================================================================
 * Public API
 * ============================================================================
 */

/* Get current statistics */
void ag_get_stats(ag_stats_t *stats);

/* Export stats to JSON file */
void ag_export_stats(const char *filepath);

/* Set policy mode */
typedef enum {
  AG_POLICY_HEURISTIC = 0, /* Simple size-based heuristic */
  AG_POLICY_BANDIT = 1,    /* Thompson Sampling bandit */
} ag_policy_mode_t;

void ag_set_policy(ag_policy_mode_t mode);

/* Force all allocations to a specific lifetime class (for testing) */
void ag_force_lifetime(ag_lifetime_t lt);
void ag_unforce_lifetime(void);

/* Initialize/shutdown (called automatically, but can be explicit) */
void ag_init(void);
void ag_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* AG_ALLOC_H */
