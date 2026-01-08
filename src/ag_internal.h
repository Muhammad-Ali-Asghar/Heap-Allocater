#ifndef AG_INTERNAL_H
#define AG_INTERNAL_H

#include "ag_alloc.h"
#include <pthread.h>
#include <stdbool.h>

/* ============================================================================
 * Block Header - stored before each allocation
 * ============================================================================
 */
typedef struct {
  uint32_t size;          /* Requested size */
  uint32_t rounded_size;  /* Actual allocated size (with alignment) */
  uint32_t callsite_id;   /* Hash of return address for policy */
  uint64_t alloc_epoch;   /* Epoch at allocation time */
  uint8_t region;         /* AG_REGION_* */
  uint8_t lifetime_class; /* Predicted AG_LT_* */
  uint8_t flags;          /* BLOCK_FLAG_* */
  uint8_t size_class_idx; /* Index into size class array (small only) */
  uint32_t magic;         /* Debug: 0xAGALLOC for corruption detection */
} ag_block_header_t;

#define AG_HEADER_MAGIC 0xA6A110C0

/* Flags */
#define BLOCK_FLAG_ALLOCATED 0x01
#define BLOCK_FLAG_SAMPLED 0x02 /* Was this allocation sampled for tracing? */

/* Ensure header is 32 bytes (aligned for 16-byte user data alignment) */
_Static_assert(sizeof(ag_block_header_t) == 32,
               "Block header must be 32 bytes");

/* ============================================================================
 * Page Metadata - tracks per-page state
 * ============================================================================
 */
typedef struct ag_page_meta {
  void *base_addr;           /* Start of this page */
  uint8_t owner_lifetime;    /* Which lifetime class owns this page */
  uint8_t size_class_idx;    /* Which size class (for small region) */
  uint16_t inuse_count;      /* Number of live allocations */
  uint16_t free_count;       /* Number of freed slots */
  uint16_t total_slots;      /* Total slots in this page */
  struct ag_page_meta *next; /* Linked list */
  struct ag_page_meta *prev;
} ag_page_meta_t;

/* ============================================================================
 * Free List Node (for medium region)
 * ============================================================================
 */
typedef struct ag_free_node {
  size_t size;
  struct ag_free_node *next;
  struct ag_free_node *prev;
} ag_free_node_t;

/* ============================================================================
 * Global Allocator State
 * ============================================================================
 */
typedef struct {
  bool initialized;
  pthread_mutex_t global_lock;

  /* Epoch counter for lifetime tracking */
  uint64_t global_epoch;

  /* Small region: [lifetime][size_class] -> page list */
  ag_page_meta_t *small_pages[AG_LT_COUNT][AG_SMALL_SIZE_CLASSES];
  ag_page_meta_t *small_pages_current[AG_LT_COUNT][AG_SMALL_SIZE_CLASSES];

  /* Medium region: [lifetime] -> free list head */
  ag_free_node_t *medium_free_lists[AG_LT_COUNT];

  /* Statistics */
  ag_stats_t stats;

  /* Policy configuration */
  ag_policy_mode_t policy_mode;
  bool force_lifetime_enabled;
  ag_lifetime_t forced_lifetime;

  /* Original libc functions (for pass-through and fallback) */
  void *(*real_malloc)(size_t);
  void (*real_free)(void *);
  void *(*real_realloc)(void *, size_t);
  void *(*real_calloc)(size_t, size_t);

} ag_allocator_t;

/* Global instance */
extern ag_allocator_t g_ag;

/* ============================================================================
 * Internal Functions
 * ============================================================================
 */

/* Interposer */
void ag_interposer_init(void);

/* Regions */
void *ag_small_alloc(size_t size, ag_lifetime_t lt);
void ag_small_free(void *ptr, ag_block_header_t *header);
void *ag_medium_alloc(size_t size, ag_lifetime_t lt);
void ag_medium_free(void *ptr, ag_block_header_t *header);
void *ag_large_alloc(size_t size, ag_lifetime_t lt);
void ag_large_free(void *ptr, ag_block_header_t *header);

/* Page manager */
ag_page_meta_t *ag_page_acquire(ag_lifetime_t lt, uint8_t size_class_idx);
void ag_page_release(ag_page_meta_t *page);

/* Utilities */
static inline size_t ag_align_up(size_t size, size_t align) {
  return (size + align - 1) & ~(align - 1);
}

static inline int ag_get_size_class(size_t size) {
  for (int i = 0; i < AG_SMALL_SIZE_CLASSES; i++) {
    if (size <= AG_SIZE_CLASSES[i]) {
      return i;
    }
  }
  return -1; /* Too large for small region */
}

static inline ag_region_t ag_get_region(size_t size) {
  if (size <= AG_SMALL_MAX)
    return AG_REGION_SMALL;
  if (size <= AG_MEDIUM_MAX)
    return AG_REGION_MEDIUM;
  return AG_REGION_LARGE;
}

/* Get header from user pointer */
static inline ag_block_header_t *ag_get_header(void *ptr) {
  return (ag_block_header_t *)((char *)ptr - sizeof(ag_block_header_t));
}

/* Get user pointer from header */
static inline void *ag_get_user_ptr(ag_block_header_t *header) {
  return (void *)((char *)header + sizeof(ag_block_header_t));
}

#endif /* AG_INTERNAL_H */
