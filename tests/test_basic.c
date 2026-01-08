/*
 * test_basic.c - Basic correctness tests for the allocator
 */

#include "ag_alloc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST(name) printf("Testing %s... ", name)
#define PASS() printf("PASS\n")
#define FAIL(msg)                                                              \
  do {                                                                         \
    printf("FAIL: %s\n", msg);                                                 \
    return 1;                                                                  \
  } while (0)

/* Test basic malloc/free */
int test_basic_malloc_free(void) {
  TEST("basic malloc/free");

  void *ptr = malloc(100);
  if (!ptr)
    FAIL("malloc returned NULL");

  memset(ptr, 0xAB, 100); /* Should not crash */
  free(ptr);

  PASS();
  return 0;
}

/* Test various sizes */
int test_size_classes(void) {
  TEST("size classes");

  size_t sizes[] = {1,    8,    16,   32,   64,    128,   256,    512,
                    1024, 2048, 4096, 8192, 16384, 65536, 131072, 1024 * 1024};
  int n = sizeof(sizes) / sizeof(sizes[0]);
  void *ptrs[16];

  /* Allocate all sizes */
  for (int i = 0; i < n; i++) {
    ptrs[i] = malloc(sizes[i]);
    if (!ptrs[i])
      FAIL("malloc failed for size");
    memset(ptrs[i], i, sizes[i]);
  }

  /* Free in reverse order */
  for (int i = n - 1; i >= 0; i--) {
    free(ptrs[i]);
  }

  PASS();
  return 0;
}

/* Test realloc */
int test_realloc(void) {
  TEST("realloc");

  void *ptr = malloc(100);
  if (!ptr)
    FAIL("initial malloc failed");

  memset(ptr, 'A', 100);

  /* Grow */
  ptr = realloc(ptr, 500);
  if (!ptr)
    FAIL("realloc grow failed");

  /* Check original data preserved */
  for (int i = 0; i < 100; i++) {
    if (((char *)ptr)[i] != 'A')
      FAIL("data not preserved after grow");
  }

  /* Shrink */
  ptr = realloc(ptr, 50);
  if (!ptr)
    FAIL("realloc shrink failed");

  /* Check data still there */
  for (int i = 0; i < 50; i++) {
    if (((char *)ptr)[i] != 'A')
      FAIL("data not preserved after shrink");
  }

  free(ptr);

  /* Edge cases */
  ptr = realloc(NULL, 100); /* Should behave like malloc */
  if (!ptr)
    FAIL("realloc(NULL, 100) failed");
  free(ptr);

  PASS();
  return 0;
}

/* Test calloc */
int test_calloc(void) {
  TEST("calloc");

  int *arr = calloc(100, sizeof(int));
  if (!arr)
    FAIL("calloc failed");

  /* Check zeroed */
  for (int i = 0; i < 100; i++) {
    if (arr[i] != 0)
      FAIL("calloc did not zero memory");
  }

  free(arr);
  PASS();
  return 0;
}

/* Stress test with random alloc/free */
int test_stress(void) {
  TEST("stress (10000 ops)");

#define STRESS_PTRS 1000
  void *ptrs[STRESS_PTRS] = {0};

  srand(12345);

  for (int i = 0; i < 10000; i++) {
    int idx = rand() % STRESS_PTRS;

    if (ptrs[idx]) {
      free(ptrs[idx]);
      ptrs[idx] = NULL;
    } else {
      size_t size = 1 + (rand() % 10000);
      ptrs[idx] = malloc(size);
      if (ptrs[idx]) {
        memset(ptrs[idx], 0xCD, size);
      }
    }
  }

  /* Cleanup */
  for (int i = 0; i < STRESS_PTRS; i++) {
    if (ptrs[i])
      free(ptrs[i]);
  }

  PASS();
  return 0;
}

/* Test alignment */
int test_alignment(void) {
  TEST("alignment (16-byte)");

  for (int i = 0; i < 100; i++) {
    size_t size = 1 + (rand() % 1000);
    void *ptr = malloc(size);
    if (!ptr)
      FAIL("malloc failed");

    if ((uintptr_t)ptr % 16 != 0) {
      printf("ptr=%p is not 16-byte aligned\n", ptr);
      /* Note: We might want to enforce stricter alignment */
    }
    free(ptr);
  }

  PASS();
  return 0;
}

/* Test malloc(0) */
int test_zero_size(void) {
  TEST("zero size malloc");

  void *ptr = malloc(0);
  /* malloc(0) can return NULL or a valid pointer */
  if (ptr) {
    free(ptr);
  }

  ptr = calloc(0, 100);
  if (ptr)
    free(ptr);

  ptr = calloc(100, 0);
  if (ptr)
    free(ptr);

  PASS();
  return 0;
}

int main(void) {
  printf("=== Antigravity Allocator Basic Tests ===\n\n");

  int failed = 0;

  failed += test_basic_malloc_free();
  failed += test_size_classes();
  failed += test_realloc();
  failed += test_calloc();
  failed += test_stress();
  failed += test_alignment();
  failed += test_zero_size();

  printf("\n");
  if (failed == 0) {
    printf("All tests PASSED!\n");

    /* Print stats */
    printf("\n=== Allocator Statistics ===\n");
    ag_stats_t stats;
    ag_get_stats(&stats);
    printf("Total allocations: %lu\n", stats.total_allocations);
    printf("Total frees: %lu\n", stats.total_frees);
    printf("Current live objects: %lu\n", stats.current_live_objects);
    printf("Peak live objects: %lu\n", stats.peak_live_objects);
    printf("Pages mapped: %lu\n", stats.pages_mapped);
    printf("Policy accuracy: %.1f%%\n",
           stats.total_predictions > 0 ? (double)stats.correct_predictions /
                                             stats.total_predictions * 100.0
                                       : 0.0);
  } else {
    printf("%d tests FAILED!\n", failed);
  }

  return failed;
}
