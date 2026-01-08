/*
 * regions.c - Multi-region allocator implementation
 *
 * Small region: Slab-style bins for sizes <= 2KB
 * Medium region: Segregated free lists for 2KB - 128KB
 * Large region: Direct mmap for > 128KB
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "ag_internal.h"

/* ============================================================================
 * Small Region: Slab-style allocator
 * ============================================================================
 *
 * Each page is dedicated to a single (lifetime, size_class) pair.
 * Objects are allocated bump-pointer style until the page is full.
 */

/* Get slot size including header */
static inline size_t ag_slot_size(int size_class_idx) {
  return sizeof(ag_block_header_t) + AG_SIZE_CLASSES[size_class_idx];
}

/* Allocate a new page for small objects */
static ag_page_meta_t *ag_small_page_alloc(ag_lifetime_t lt,
                                           int size_class_idx) {
  /* Map a new page */
  void *page = mmap(NULL, AG_PAGE_SIZE, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (page == MAP_FAILED) {
    return NULL;
  }

  /* Allocate page metadata (from system malloc to avoid recursion) */
  ag_page_meta_t *meta = g_ag.real_malloc(sizeof(ag_page_meta_t));
  if (!meta) {
    munmap(page, AG_PAGE_SIZE);
    return NULL;
  }

  size_t slot_sz = ag_slot_size(size_class_idx);

  meta->base_addr = page;
  meta->owner_lifetime = (uint8_t)lt;
  meta->size_class_idx = (uint8_t)size_class_idx;
  meta->inuse_count = 0;
  meta->free_count = 0;
  meta->total_slots = (uint16_t)(AG_PAGE_SIZE / slot_sz);
  meta->next = NULL;
  meta->prev = NULL;

  /* Link into page list */
  ag_page_meta_t *current = g_ag.small_pages_current[lt][size_class_idx];
  if (current) {
    meta->prev = current;
    current->next = meta;
  } else {
    g_ag.small_pages[lt][size_class_idx] = meta;
  }
  g_ag.small_pages_current[lt][size_class_idx] = meta;

  g_ag.stats.pages_mapped++;

  return meta;
}

void *ag_small_alloc(size_t size, ag_lifetime_t lt) {
  int size_class_idx = ag_get_size_class(size);
  if (size_class_idx < 0)
    return NULL;

  size_t slot_sz = ag_slot_size(size_class_idx);
  size_t object_size = AG_SIZE_CLASSES[size_class_idx];

  /* Get current page for this (lifetime, size_class) */
  ag_page_meta_t *page = g_ag.small_pages_current[lt][size_class_idx];

  /* Need a new page? */
  if (!page || page->inuse_count >= page->total_slots) {
    page = ag_small_page_alloc(lt, size_class_idx);
    if (!page)
      return NULL;
  }

  /* Allocate from this page (bump pointer) */
  size_t offset = (size_t)page->inuse_count * slot_sz;
  ag_block_header_t *header =
      (ag_block_header_t *)((char *)page->base_addr + offset);

  /* Fill header */
  header->size = (uint32_t)size;
  header->rounded_size = (uint32_t)object_size;
  header->region = AG_REGION_SMALL;
  header->lifetime_class = (uint8_t)lt;
  header->flags = BLOCK_FLAG_ALLOCATED;
  header->size_class_idx = (uint8_t)size_class_idx;
  header->magic = AG_HEADER_MAGIC;

  page->inuse_count++;

  /* Track internal fragmentation */
  g_ag.stats.internal_fragmentation += object_size - size;
  g_ag.stats.bytes_allocated += object_size;
  g_ag.stats.current_live_bytes += object_size;
  if (g_ag.stats.current_live_bytes > g_ag.stats.peak_live_bytes) {
    g_ag.stats.peak_live_bytes = g_ag.stats.current_live_bytes;
  }

  return ag_get_user_ptr(header);
}

void ag_small_free(void *ptr, ag_block_header_t *header) {
  /* Mark as freed */
  header->flags &= ~BLOCK_FLAG_ALLOCATED;
  header->magic = 0; /* Invalidate to catch double-free */

  /* Update stats */
  g_ag.stats.internal_fragmentation -= (header->rounded_size - header->size);
  g_ag.stats.bytes_freed += header->rounded_size;
  g_ag.stats.current_live_bytes -= header->rounded_size;

  /* TODO: Find the page and update free_count
   * If page becomes fully free, mark as reclaimable
   * For now, we don't reclaim small pages (simplified)
   */
}

/* ============================================================================
 * Medium Region: Segregated Free Lists
 * ============================================================================
 *
 * For allocations 2KB - 128KB.
 * Uses segregated free lists with first-fit and coalescing.
 */

/* Minimum chunk size for medium allocations */
#define MEDIUM_MIN_CHUNK (sizeof(ag_block_header_t) + sizeof(ag_free_node_t))

void *ag_medium_alloc(size_t size, ag_lifetime_t lt) {
  size_t total_size = sizeof(ag_block_header_t) + ag_align_up(size, 16);

  /* Search free list for this lifetime class */
  ag_free_node_t *prev = NULL;
  ag_free_node_t *curr = g_ag.medium_free_lists[lt];

  while (curr) {
    if (curr->size >= total_size) {
      /* Found a fit - remove from free list */
      if (prev) {
        prev->next = curr->next;
      } else {
        g_ag.medium_free_lists[lt] = curr->next;
      }

      /* Split if there's enough remaining */
      if (curr->size >= total_size + MEDIUM_MIN_CHUNK) {
        ag_free_node_t *remainder =
            (ag_free_node_t *)((char *)curr + total_size);
        remainder->size = curr->size - total_size;
        remainder->next = g_ag.medium_free_lists[lt];
        remainder->prev = NULL;
        g_ag.medium_free_lists[lt] = remainder;
      }

      /* Setup header */
      ag_block_header_t *header = (ag_block_header_t *)curr;
      header->size = (uint32_t)size;
      header->rounded_size = (uint32_t)(total_size - sizeof(ag_block_header_t));
      header->region = AG_REGION_MEDIUM;
      header->lifetime_class = (uint8_t)lt;
      header->flags = BLOCK_FLAG_ALLOCATED;
      header->magic = AG_HEADER_MAGIC;

      g_ag.stats.bytes_allocated += header->rounded_size;
      g_ag.stats.current_live_bytes += header->rounded_size;
      if (g_ag.stats.current_live_bytes > g_ag.stats.peak_live_bytes) {
        g_ag.stats.peak_live_bytes = g_ag.stats.current_live_bytes;
      }

      return ag_get_user_ptr(header);
    }
    prev = curr;
    curr = curr->next;
  }

  /* No suitable block - mmap new chunk */
  size_t map_size = ag_align_up(total_size, AG_PAGE_SIZE);
  void *chunk = mmap(NULL, map_size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (chunk == MAP_FAILED) {
    return NULL;
  }

  g_ag.stats.pages_mapped += map_size / AG_PAGE_SIZE;

  /* If we over-allocated, put remainder on free list */
  if (map_size > total_size + MEDIUM_MIN_CHUNK) {
    ag_free_node_t *remainder = (ag_free_node_t *)((char *)chunk + total_size);
    remainder->size = map_size - total_size;
    remainder->next = g_ag.medium_free_lists[lt];
    remainder->prev = NULL;
    g_ag.medium_free_lists[lt] = remainder;
  }

  /* Setup header */
  ag_block_header_t *header = (ag_block_header_t *)chunk;
  header->size = (uint32_t)size;
  header->rounded_size = (uint32_t)(total_size - sizeof(ag_block_header_t));
  header->region = AG_REGION_MEDIUM;
  header->lifetime_class = (uint8_t)lt;
  header->flags = BLOCK_FLAG_ALLOCATED;
  header->magic = AG_HEADER_MAGIC;

  g_ag.stats.bytes_allocated += header->rounded_size;
  g_ag.stats.current_live_bytes += header->rounded_size;
  if (g_ag.stats.current_live_bytes > g_ag.stats.peak_live_bytes) {
    g_ag.stats.peak_live_bytes = g_ag.stats.current_live_bytes;
  }

  return ag_get_user_ptr(header);
}

void ag_medium_free(void *ptr, ag_block_header_t *header) {
  ag_lifetime_t lt = (ag_lifetime_t)header->lifetime_class;
  size_t total_size = sizeof(ag_block_header_t) + header->rounded_size;

  /* Update stats */
  g_ag.stats.bytes_freed += header->rounded_size;
  g_ag.stats.current_live_bytes -= header->rounded_size;

  /* Invalidate header */
  header->magic = 0;
  header->flags = 0;

  /* Add to free list */
  ag_free_node_t *node = (ag_free_node_t *)header;
  node->size = total_size;
  node->next = g_ag.medium_free_lists[lt];
  node->prev = NULL;
  if (g_ag.medium_free_lists[lt]) {
    g_ag.medium_free_lists[lt]->prev = node;
  }
  g_ag.medium_free_lists[lt] = node;

  /* TODO: Coalescing with adjacent free blocks */
}

/* ============================================================================
 * Large Region: Direct mmap
 * ============================================================================
 */

void *ag_large_alloc(size_t size, ag_lifetime_t lt) {
  size_t total_size =
      sizeof(ag_block_header_t) + ag_align_up(size, AG_PAGE_SIZE);

  void *chunk = mmap(NULL, total_size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (chunk == MAP_FAILED) {
    return NULL;
  }

  g_ag.stats.pages_mapped += total_size / AG_PAGE_SIZE;

  ag_block_header_t *header = (ag_block_header_t *)chunk;
  header->size = (uint32_t)size;
  header->rounded_size = (uint32_t)(total_size - sizeof(ag_block_header_t));
  header->region = AG_REGION_LARGE;
  header->lifetime_class = (uint8_t)lt;
  header->flags = BLOCK_FLAG_ALLOCATED;
  header->magic = AG_HEADER_MAGIC;

  g_ag.stats.bytes_allocated += header->rounded_size;
  g_ag.stats.current_live_bytes += header->rounded_size;
  if (g_ag.stats.current_live_bytes > g_ag.stats.peak_live_bytes) {
    g_ag.stats.peak_live_bytes = g_ag.stats.current_live_bytes;
  }

  return ag_get_user_ptr(header);
}

void ag_large_free(void *ptr, ag_block_header_t *header) {
  size_t total_size = sizeof(ag_block_header_t) + header->rounded_size;

  g_ag.stats.bytes_freed += header->rounded_size;
  g_ag.stats.current_live_bytes -= header->rounded_size;
  g_ag.stats.pages_mapped -= total_size / AG_PAGE_SIZE;
  g_ag.stats.pages_reclaimable++; /* Actually reclaiming this */

  /* Immediately unmap */
  munmap(header, total_size);
}
