/*
 * heuristic.h - Simple size-based heuristic policy
 */

#ifndef AG_HEURISTIC_H
#define AG_HEURISTIC_H

#include "policy.h"

void heuristic_init(void);
ag_lifetime_t heuristic_predict(ag_features_t *features);

#endif /* AG_HEURISTIC_H */
