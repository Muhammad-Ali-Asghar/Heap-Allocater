/*
 * bandit.h - Thompson Sampling contextual bandit policy
 */

#ifndef AG_BANDIT_H
#define AG_BANDIT_H

#include "policy.h"

void bandit_init(void);
void bandit_shutdown(void);
ag_lifetime_t bandit_predict(ag_features_t *features);
void bandit_update(ag_features_t *features, ag_lifetime_t predicted,
                   ag_lifetime_t true_class, uint64_t lifetime_epochs);

#endif /* AG_BANDIT_H */
