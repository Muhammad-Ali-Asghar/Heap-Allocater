/*
 * bandit.c - Thompson Sampling contextual bandit for lifetime prediction
 *
 * Uses per-callsite statistics to learn which lifetime class is best for
 * allocations from each call site. Thompson Sampling provides automatic
 * exploration/exploitation balance.
 *
 * For each (callsite, action) pair, we maintain:
 * - alpha: success count (correct predictions)
 * - beta: failure count (incorrect predictions)
 *
 * These form a Beta distribution; we sample from each and pick the highest.
 */

#include "bandit.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ============================================================================
 * Configuration
 * ============================================================================
 */

#define BANDIT_HASH_SIZE 4096        /* Callsite hash table size */
#define BANDIT_EXPLORATION_RATE 0.01 /* 1% random exploration */
#define BANDIT_PRIOR_ALPHA 1.0       /* Prior alpha (uniform) */
#define BANDIT_PRIOR_BETA 1.0        /* Prior beta (uniform) */

/* ============================================================================
 * Data Structures
 * ============================================================================
 */

/* Per-action statistics */
typedef struct {
  double alpha; /* Successes + prior */
  double beta;  /* Failures + prior */
} bandit_arm_t;

/* Per-callsite entry */
typedef struct bandit_entry {
  uint32_t callsite_id;
  bandit_arm_t arms[AG_LT_COUNT];
  ag_lifetime_t cached_prediction; /* Cached for fast path */
  uint32_t cache_valid;
  struct bandit_entry *next;
} bandit_entry_t;

/* Global bandit state */
static struct {
  bandit_entry_t *table[BANDIT_HASH_SIZE];
  uint64_t total_predictions;
  uint64_t cache_hits;
  uint64_t cache_misses;
  unsigned int seed;
} bandit_state;

/* ============================================================================
 * Random Number Generation (simple xorshift for speed)
 * ============================================================================
 */

static inline uint32_t xorshift32(void) {
  uint32_t x = bandit_state.seed;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  bandit_state.seed = x;
  return x;
}

static inline double random_uniform(void) {
  return (double)xorshift32() / (double)UINT32_MAX;
}

/* Approximate Beta distribution sampling using the gamma distribution trick:
 * If X ~ Gamma(alpha, 1) and Y ~ Gamma(beta, 1), then X/(X+Y) ~ Beta(alpha,
 * beta)
 *
 * For simplicity, we use a quick approximation based on the mean and variance.
 * This is not exact but good enough for our purposes.
 */
static double sample_beta(double alpha, double beta) {
  /* Quick approximation: mean + noise scaled by variance */
  double mean = alpha / (alpha + beta);
  double var =
      (alpha * beta) / ((alpha + beta) * (alpha + beta) * (alpha + beta + 1));
  double stddev = sqrt(var);

  /* Box-Muller for normal approximation */
  double u1 = random_uniform();
  double u2 = random_uniform();
  if (u1 < 1e-10)
    u1 = 1e-10;
  double z = sqrt(-2.0 * log(u1)) * cos(2.0 * M_PI * u2);

  double sample = mean + z * stddev;
  if (sample < 0.0)
    sample = 0.0;
  if (sample > 1.0)
    sample = 1.0;
  return sample;
}

/* ============================================================================
 * Hash Table Operations
 * ============================================================================
 */

static inline uint32_t hash_callsite(uint32_t callsite_id) {
  return callsite_id % BANDIT_HASH_SIZE;
}

static bandit_entry_t *find_or_create_entry(uint32_t callsite_id) {
  uint32_t idx = hash_callsite(callsite_id);
  bandit_entry_t *entry = bandit_state.table[idx];

  /* Search chain */
  while (entry) {
    if (entry->callsite_id == callsite_id) {
      return entry;
    }
    entry = entry->next;
  }

  /* Create new entry */
  entry = g_ag.real_malloc(sizeof(bandit_entry_t));
  if (!entry)
    return NULL;

  entry->callsite_id = callsite_id;
  entry->cache_valid = 0;
  entry->cached_prediction = AG_LT_MEDIUM;

  /* Initialize arms with prior */
  for (int i = 0; i < AG_LT_COUNT; i++) {
    entry->arms[i].alpha = BANDIT_PRIOR_ALPHA;
    entry->arms[i].beta = BANDIT_PRIOR_BETA;
  }

  /* Insert at head of chain */
  entry->next = bandit_state.table[idx];
  bandit_state.table[idx] = entry;

  return entry;
}

/* ============================================================================
 * Public API
 * ============================================================================
 */

void bandit_init(void) {
  memset(&bandit_state, 0, sizeof(bandit_state));
  bandit_state.seed = (uint32_t)time(NULL) ^ (uint32_t)getpid();
}

void bandit_shutdown(void) {
  /* Free all entries */
  for (int i = 0; i < BANDIT_HASH_SIZE; i++) {
    bandit_entry_t *entry = bandit_state.table[i];
    while (entry) {
      bandit_entry_t *next = entry->next;
      g_ag.real_free(entry);
      entry = next;
    }
  }
}

ag_lifetime_t bandit_predict(ag_features_t *features) {
  bandit_entry_t *entry = find_or_create_entry(features->callsite_id);
  if (!entry) {
    /* Fallback to medium on allocation failure */
    return AG_LT_MEDIUM;
  }

  bandit_state.total_predictions++;

  /* Check cache for fast path */
  if (entry->cache_valid) {
    bandit_state.cache_hits++;
    return entry->cached_prediction;
  }
  bandit_state.cache_misses++;

  /* Exploration: with small probability, choose randomly */
  if (random_uniform() < BANDIT_EXPLORATION_RATE) {
    ag_lifetime_t choice = (ag_lifetime_t)(xorshift32() % AG_LT_COUNT);
    entry->cached_prediction = choice;
    entry->cache_valid = 1;
    return choice;
  }

  /* Thompson Sampling: sample from each arm's Beta distribution */
  double best_sample = -1.0;
  ag_lifetime_t best_action = AG_LT_MEDIUM;

  for (int i = 0; i < AG_LT_COUNT; i++) {
    double sample = sample_beta(entry->arms[i].alpha, entry->arms[i].beta);
    if (sample > best_sample) {
      best_sample = sample;
      best_action = (ag_lifetime_t)i;
    }
  }

  /* Cache prediction */
  entry->cached_prediction = best_action;
  entry->cache_valid = 1;

  return best_action;
}

void bandit_update(ag_features_t *features, ag_lifetime_t predicted,
                   ag_lifetime_t true_class, uint64_t lifetime_epochs) {
  (void)lifetime_epochs; /* Not used directly, true_class already computed */

  bandit_entry_t *entry = find_or_create_entry(features->callsite_id);
  if (!entry)
    return;

  /* Invalidate cache (distribution changed) */
  entry->cache_valid = 0;

  /* Update the predicted arm based on correctness */
  if (predicted == true_class) {
    /* Success: increment alpha */
    entry->arms[predicted].alpha += 1.0;
  } else {
    /* Failure: increment beta for predicted, also boost the true class */
    entry->arms[predicted].beta += 1.0;
    entry->arms[true_class].alpha += 0.5; /* Partial credit to correct answer */
  }

  /* Decay to prevent unbounded growth (soft reset) */
  double decay_threshold = 1000.0;
  for (int i = 0; i < AG_LT_COUNT; i++) {
    if (entry->arms[i].alpha + entry->arms[i].beta > decay_threshold) {
      entry->arms[i].alpha *= 0.9;
      entry->arms[i].beta *= 0.9;
    }
  }
}
