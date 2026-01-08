/*
 * interposer.c - malloc/free/realloc/calloc interposition
 *
 * This file provides the public malloc API that intercepts allocations
 * and routes them through our lifetime-aware allocator.
 *
 * Key challenge: dlsym() calls calloc() internally on glibc, so we need
 * a bootstrap allocator that doesn't depend on dlsym.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../policy/policy.h"
#include "ag_internal.h"

/* Global allocator instance */
ag_allocator_t g_ag = {0};

/* ============================================================================
 * Bootstrap allocator for very early allocations
 *
 * This handles allocations that occur before dlsym returns and we have
 * access to the real libc functions.
 * ============================================================================
 */
static char bootstrap_buffer[262144]; /* 256KB */
static volatile size_t bootstrap_offset = 0;
static volatile int init_state =
    0; /* 0=uninitialized, 1=initializing, 2=ready */

static void *bootstrap_alloc(size_t size) {
  size = (size + 15) & ~(size_t)15; /* 16-byte align */

  size_t old_offset = bootstrap_offset;
  size_t new_offset = old_offset + size;

  if (new_offset > sizeof(bootstrap_buffer)) {
    return NULL; /* Out of bootstrap space */
  }

  /* Simple bump allocation (not thread-safe, but OK for early init) */
  bootstrap_offset = new_offset;
  return bootstrap_buffer + old_offset;
}

static int is_bootstrap_ptr(void *ptr) {
  return (char *)ptr >= bootstrap_buffer &&
         (char *)ptr < bootstrap_buffer + sizeof(bootstrap_buffer);
}

/* ============================================================================
 * Lazy Initialization (no constructor to avoid ordering issues)
 * ============================================================================
 */

static void ensure_initialized(void) {
  if (init_state == 2)
    return; /* Fast path: already initialized */

  if (init_state == 0) {
    init_state = 1; /* Mark as initializing */

    /* Load real functions - this may call calloc via dlsym */
    g_ag.real_malloc = dlsym(RTLD_NEXT, "malloc");
    g_ag.real_free = dlsym(RTLD_NEXT, "free");
    g_ag.real_realloc = dlsym(RTLD_NEXT, "realloc");
    g_ag.real_calloc = dlsym(RTLD_NEXT, "calloc");

    if (!g_ag.real_malloc || !g_ag.real_free) {
      const char *msg = "antigravity: failed to load libc\n";
      write(STDERR_FILENO, msg, strlen(msg));
      _exit(1);
    }

    /* Initialize mutex and policy */
    pthread_mutex_init(&g_ag.global_lock, NULL);

    /* Check environment variables */
    const char *policy_env = getenv("AG_POLICY");
    if (policy_env && strcmp(policy_env, "bandit") == 0) {
      g_ag.policy_mode = AG_POLICY_BANDIT;
    } else {
      g_ag.policy_mode = AG_POLICY_HEURISTIC;
    }

    const char *force_lt = getenv("AG_FORCE_LT");
    if (force_lt) {
      if (strcmp(force_lt, "short") == 0) {
        g_ag.force_lifetime_enabled = true;
        g_ag.forced_lifetime = AG_LT_SHORT;
      } else if (strcmp(force_lt, "medium") == 0) {
        g_ag.force_lifetime_enabled = true;
        g_ag.forced_lifetime = AG_LT_MEDIUM;
      } else if (strcmp(force_lt, "long") == 0) {
        g_ag.force_lifetime_enabled = true;
        g_ag.forced_lifetime = AG_LT_LONG;
      }
    }

    policy_init();
    g_ag.initialized = true;
    init_state = 2; /* Fully initialized */
  }
}

/* Called at library unload */
__attribute__((destructor)) static void ag_destructor(void) {
  if (init_state != 2)
    return;

  const char *stats_file = getenv("AG_STATS_FILE");
  if (!stats_file)
    stats_file = "/tmp/ag_stats.json";
  ag_export_stats(stats_file);

  policy_shutdown();
  pthread_mutex_destroy(&g_ag.global_lock);
}

/* ============================================================================
 * Public API implementations
 * ============================================================================
 */

void ag_init(void) { ensure_initialized(); }
void ag_shutdown(void) { ag_destructor(); }
void ag_set_policy(ag_policy_mode_t mode) { g_ag.policy_mode = mode; }

void ag_force_lifetime(ag_lifetime_t lt) {
  g_ag.force_lifetime_enabled = true;
  g_ag.forced_lifetime = lt;
}

void ag_unforce_lifetime(void) { g_ag.force_lifetime_enabled = false; }

/* ============================================================================
 * Core Allocation Logic
 * ============================================================================
 */

static void *ag_malloc_internal(size_t size) {
  if (size == 0)
    size = 1;

  ag_lifetime_t lt;
  if (g_ag.force_lifetime_enabled) {
    lt = g_ag.forced_lifetime;
  } else {
    ag_features_t features = {.size = size,
                              .size_class = ag_get_size_class(size),
                              .callsite_id =
                                  0, /* Skip callsite tracking for simplicity */
                              .heap_pressure = 0};
    lt = policy_predict(&features);
  }

  void *ptr = NULL;
  ag_region_t region = ag_get_region(size);

  pthread_mutex_lock(&g_ag.global_lock);

  switch (region) {
  case AG_REGION_SMALL:
    ptr = ag_small_alloc(size, lt);
    break;
  case AG_REGION_MEDIUM:
    ptr = ag_medium_alloc(size, lt);
    break;
  case AG_REGION_LARGE:
    ptr = ag_large_alloc(size, lt);
    break;
  default:
    break;
  }

  if (ptr) {
    g_ag.stats.total_allocations++;
    g_ag.stats.current_live_objects++;
    if (g_ag.stats.current_live_objects > g_ag.stats.peak_live_objects) {
      g_ag.stats.peak_live_objects = g_ag.stats.current_live_objects;
    }
    g_ag.stats.allocs_by_lifetime[lt]++;
    g_ag.stats.allocs_by_region[region]++;

    ag_block_header_t *header = ag_get_header(ptr);
    header->alloc_epoch = g_ag.global_epoch++;
  }

  pthread_mutex_unlock(&g_ag.global_lock);
  return ptr;
}

static void ag_free_internal(void *ptr) {
  if (!ptr)
    return;

  ag_block_header_t *header = ag_get_header(ptr);

  if (header->magic != AG_HEADER_MAGIC) {
    /* Not our allocation */
    if (g_ag.real_free) {
      g_ag.real_free(ptr);
    }
    return;
  }

  pthread_mutex_lock(&g_ag.global_lock);

  uint64_t lifetime_epochs = g_ag.global_epoch - header->alloc_epoch;
  ag_features_t features = {.size = header->size,
                            .size_class = header->size_class_idx,
                            .callsite_id = header->callsite_id,
                            .heap_pressure = 0};
  policy_on_free(&features, header->lifetime_class, lifetime_epochs);

  switch ((ag_region_t)header->region) {
  case AG_REGION_SMALL:
    ag_small_free(ptr, header);
    break;
  case AG_REGION_MEDIUM:
    ag_medium_free(ptr, header);
    break;
  case AG_REGION_LARGE:
    ag_large_free(ptr, header);
    break;
  default:
    break;
  }

  g_ag.stats.total_frees++;
  g_ag.stats.current_live_objects--;

  pthread_mutex_unlock(&g_ag.global_lock);
}

/* ============================================================================
 * Interposed malloc family
 * ============================================================================
 */

void *malloc(size_t size) {
  /* During early init or if still initializing */
  if (init_state != 2) {
    if (init_state == 0 && size > 0) {
      ensure_initialized();
    }
    if (init_state != 2) {
      return bootstrap_alloc(size);
    }
  }

  return ag_malloc_internal(size);
}

void free(void *ptr) {
  if (!ptr)
    return;

  /* Bootstrap memory is never freed */
  if (is_bootstrap_ptr(ptr))
    return;

  /* Not fully initialized */
  if (init_state != 2) {
    if (g_ag.real_free) {
      g_ag.real_free(ptr);
    }
    return;
  }

  ag_free_internal(ptr);
}

void *realloc(void *ptr, size_t size) {
  /* Handle NULL ptr (acts like malloc) */
  if (!ptr) {
    return malloc(size);
  }

  /* Handle size 0 (acts like free) */
  if (size == 0) {
    free(ptr);
    return NULL;
  }

  /* Bootstrap ptr */
  if (is_bootstrap_ptr(ptr)) {
    void *new_ptr = malloc(size);
    if (new_ptr) {
      /* Copy up to size bytes (we don't know original allocation size) */
      size_t offset = (char *)ptr - bootstrap_buffer;
      size_t available = sizeof(bootstrap_buffer) - offset;
      size_t copy_size = size < available ? size : available;
      memcpy(new_ptr, ptr, copy_size);
    }
    return new_ptr;
  }

  /* Not fully initialized */
  if (init_state != 2) {
    if (g_ag.real_realloc) {
      return g_ag.real_realloc(ptr, size);
    }
    return NULL;
  }

  ag_block_header_t *header = ag_get_header(ptr);

  /* Not our allocation */
  if (header->magic != AG_HEADER_MAGIC) {
    return g_ag.real_realloc(ptr, size);
  }

  /* Can shrink in place */
  if (size <= header->rounded_size) {
    header->size = size;
    return ptr;
  }

  /* Need to grow */
  void *new_ptr = ag_malloc_internal(size);
  if (new_ptr) {
    memcpy(new_ptr, ptr, header->size);
    ag_free_internal(ptr);
  }
  return new_ptr;
}

void *calloc(size_t nmemb, size_t size) {
  size_t total = nmemb * size;

  /* Check overflow */
  if (nmemb != 0 && total / nmemb != size) {
    return NULL;
  }

  /* During early init - dlsym calls calloc! */
  if (init_state != 2) {
    void *ptr = bootstrap_alloc(total);
    if (ptr) {
      memset(ptr, 0, total);
    }
    return ptr;
  }

  void *ptr = ag_malloc_internal(total);
  if (ptr) {
    memset(ptr, 0, total);
  }
  return ptr;
}

/* Return the usable size of an allocation - required for glibc compatibility */
size_t malloc_usable_size(void *ptr) {
  if (!ptr)
    return 0;

  /* Bootstrap allocations - return a reasonable size */
  if (is_bootstrap_ptr(ptr)) {
    size_t offset = (char *)ptr - bootstrap_buffer;
    return sizeof(bootstrap_buffer) - offset;
  }

  /* Not initialized - try real function */
  if (init_state != 2) {
    /* Can't call real function safely, return 0 */
    return 0;
  }

  ag_block_header_t *header = ag_get_header(ptr);

  /* Check if this is our allocation */
  if (header->magic == AG_HEADER_MAGIC) {
    return header->rounded_size;
  }

  /* Not our allocation - this shouldn't happen normally */
  /* Return 0 to be safe rather than calling glibc which might crash */
  return 0;
}
