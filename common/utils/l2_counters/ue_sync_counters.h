/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#ifndef UE_SYNC_COUNTERS_H
#define UE_SYNC_COUNTERS_H

#include "l2_counters.h"

// Process-wide, like the UE synchronization log counters.
typedef struct {
  l2c_counter_t *pss;
  l2c_counter_t *sss;
  l2c_counter_t *mib;
} ue_sync_counters_t;

extern ue_sync_counters_t ue_sync_counters;

#endif
