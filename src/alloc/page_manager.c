/*
 * page_manager.c - Page-level lifetime ownership management
 *
 * Enforces the "no lifetime mixing" rule at page granularity.
 */

#define _GNU_SOURCE
#include "ag_internal.h"
#include <sys/mman.h>

/* ============================================================================
 * Page Management
 * ============================================================================
 */

ag_page_meta_t *ag_page_acquire(ag_lifetime_t lt, uint8_t size_class_idx) {
  /* Check for an existing page with space */
  ag_page_meta_t *page = g_ag.small_pages_current[lt][size_class_idx];

  if (page && page->inuse_count < page->total_slots) {
    return page;
  }

  /* Need to allocate a new page - this is handled in regions.c */
  return NULL;
}

void ag_page_release(ag_page_meta_t *page) {
  if (!page)
    return;

  /* Check if page is fully free */
  if (page->inuse_count == 0 || (page->inuse_count == page->free_count)) {

    /* Unlink from list */
    if (page->prev) {
      page->prev->next = page->next;
    }
    if (page->next) {
      page->next->prev = page->prev;
    }

    /* Update head pointer if needed */
    ag_lifetime_t lt = (ag_lifetime_t)page->owner_lifetime;
    uint8_t sc = page->size_class_idx;

    if (g_ag.small_pages[lt][sc] == page) {
      g_ag.small_pages[lt][sc] = page->next;
    }
    if (g_ag.small_pages_current[lt][sc] == page) {
      g_ag.small_pages_current[lt][sc] = page->prev;
    }

    /* Unmap the page */
    munmap(page->base_addr, AG_PAGE_SIZE);
    g_ag.stats.pages_mapped--;
    g_ag.stats.pages_reclaimable++;

    /* Free metadata */
    g_ag.real_free(page);
  } else {
    /* Page still has live objects - track as partially free */
    g_ag.stats.pages_partially_free++;
  }
}

/* ============================================================================
 * Page Utilization Metrics
 * ============================================================================
 */

void ag_compute_page_utilization(void) {
  uint64_t partially_free = 0;
  uint64_t reclaimable = 0;

  for (int lt = 0; lt < AG_LT_COUNT; lt++) {
    for (int sc = 0; sc < AG_SMALL_SIZE_CLASSES; sc++) {
      ag_page_meta_t *page = g_ag.small_pages[lt][sc];
      while (page) {
        if (page->inuse_count == page->free_count) {
          reclaimable++;
        } else if (page->free_count > 0) {
          partially_free++;
        }
        page = page->next;
      }
    }
  }

  g_ag.stats.pages_partially_free = partially_free;
  /* Note: pages_reclaimable is updated incrementally */
}
