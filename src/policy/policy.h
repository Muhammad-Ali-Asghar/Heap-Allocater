/*
 * policy.h - Lifetime prediction policy interface
 */

#ifndef AG_POLICY_H
#define AG_POLICY_H

#include "../ag_internal.h"

/* Features available for prediction */
typedef struct {
  size_t size;           /* Requested allocation size */
  int size_class;        /* Size class index (-1 for medium/large) */
  uint32_t callsite_id;  /* Hashed return address */
  uint8_t heap_pressure; /* 0-255 indicating memory pressure */
} ag_features_t;

/* Initialize policy module */
void policy_init(void);

/* Shutdown policy module */
void policy_shutdown(void);

/* Predict lifetime class for an allocation */
ag_lifetime_t policy_predict(ag_features_t *features);

/* Update policy after a free (delayed reward) */
void policy_on_free(ag_features_t *features, ag_lifetime_t predicted,
                    uint64_t lifetime_epochs);

/* Convert epoch lifetime to lifetime class */
ag_lifetime_t epochs_to_lifetime_class(uint64_t epochs);

#endif /* AG_POLICY_H */
