/*
 * policy.c - Policy module initialization and lifetime classification
 */

#include "policy.h"
#include "bandit.h"
#include "heuristic.h"
#include <stdlib.h>

/* Epoch thresholds for lifetime classification */
#define EPOCH_SHORT_MAX 1000    /* <= 1K epochs = short */
#define EPOCH_MEDIUM_MAX 100000 /* <= 100K epochs = medium */
/* > 100K epochs = long */

void policy_init(void) {
  heuristic_init();
  bandit_init();
}

void policy_shutdown(void) { bandit_shutdown(); }

ag_lifetime_t epochs_to_lifetime_class(uint64_t epochs) {
  if (epochs <= EPOCH_SHORT_MAX) {
    return AG_LT_SHORT;
  } else if (epochs <= EPOCH_MEDIUM_MAX) {
    return AG_LT_MEDIUM;
  } else {
    return AG_LT_LONG;
  }
}

ag_lifetime_t policy_predict(ag_features_t *features) {
  if (g_ag.policy_mode == AG_POLICY_BANDIT) {
    return bandit_predict(features);
  }
  return heuristic_predict(features);
}

void policy_on_free(ag_features_t *features, ag_lifetime_t predicted,
                    uint64_t lifetime_epochs) {
  ag_lifetime_t true_class = epochs_to_lifetime_class(lifetime_epochs);

  /* Update stats */
  g_ag.stats.total_predictions++;
  if (predicted == true_class) {
    g_ag.stats.correct_predictions++;
  }

  if (g_ag.policy_mode == AG_POLICY_BANDIT) {
    bandit_update(features, predicted, true_class, lifetime_epochs);
  }
}
