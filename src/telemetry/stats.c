/*
 * stats.c - Telemetry and statistics collection
 *
 * Tracks fragmentation metrics and exports to JSON for analysis.
 */

#include "../ag_internal.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* ============================================================================
 * Statistics API
 * ============================================================================
 */

void ag_get_stats(ag_stats_t *stats) {
  if (!stats)
    return;

  pthread_mutex_lock(&g_ag.global_lock);
  memcpy(stats, &g_ag.stats, sizeof(ag_stats_t));
  pthread_mutex_unlock(&g_ag.global_lock);
}

/* ============================================================================
 * JSON Export
 * ============================================================================
 */

void ag_export_stats(const char *filepath) {
  if (!filepath)
    return;

  ag_stats_t stats;
  ag_get_stats(&stats);

  /* Calculate derived metrics */
  double prediction_accuracy = 0.0;
  if (stats.total_predictions > 0) {
    prediction_accuracy =
        (double)stats.correct_predictions / stats.total_predictions * 100.0;
  }

  double external_frag_ratio = 0.0;
  if (stats.pages_mapped > 0) {
    external_frag_ratio =
        (double)stats.pages_partially_free / stats.pages_mapped * 100.0;
  }

  /* Build JSON */
  char json[4096];
  int len = snprintf(
      json, sizeof(json),
      "{\n"
      "  \"allocator\": \"antigravity\",\n"
      "  \"version\": \"1.0\",\n"
      "  \"summary\": {\n"
      "    \"total_allocations\": %lu,\n"
      "    \"total_frees\": %lu,\n"
      "    \"current_live_objects\": %lu,\n"
      "    \"peak_live_objects\": %lu,\n"
      "    \"bytes_allocated\": %lu,\n"
      "    \"bytes_freed\": %lu,\n"
      "    \"current_live_bytes\": %lu,\n"
      "    \"peak_live_bytes\": %lu\n"
      "  },\n"
      "  \"fragmentation\": {\n"
      "    \"internal_fragmentation_bytes\": %lu,\n"
      "    \"pages_mapped\": %lu,\n"
      "    \"pages_reclaimable\": %lu,\n"
      "    \"pages_partially_free\": %lu,\n"
      "    \"external_frag_ratio_pct\": %.2f\n"
      "  },\n"
      "  \"lifetime_classes\": {\n"
      "    \"short_allocs\": %lu,\n"
      "    \"medium_allocs\": %lu,\n"
      "    \"long_allocs\": %lu\n"
      "  },\n"
      "  \"regions\": {\n"
      "    \"small_allocs\": %lu,\n"
      "    \"medium_allocs\": %lu,\n"
      "    \"large_allocs\": %lu\n"
      "  },\n"
      "  \"policy\": {\n"
      "    \"total_predictions\": %lu,\n"
      "    \"correct_predictions\": %lu,\n"
      "    \"accuracy_pct\": %.2f\n"
      "  }\n"
      "}\n",
      stats.total_allocations, stats.total_frees, stats.current_live_objects,
      stats.peak_live_objects, stats.bytes_allocated, stats.bytes_freed,
      stats.current_live_bytes, stats.peak_live_bytes,
      stats.internal_fragmentation, stats.pages_mapped, stats.pages_reclaimable,
      stats.pages_partially_free, external_frag_ratio,
      stats.allocs_by_lifetime[AG_LT_SHORT],
      stats.allocs_by_lifetime[AG_LT_MEDIUM],
      stats.allocs_by_lifetime[AG_LT_LONG],
      stats.allocs_by_region[AG_REGION_SMALL],
      stats.allocs_by_region[AG_REGION_MEDIUM],
      stats.allocs_by_region[AG_REGION_LARGE], stats.total_predictions,
      stats.correct_predictions, prediction_accuracy);

  /* Write to file using raw syscalls to avoid malloc during shutdown */
  int fd = open(filepath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0) {
    write(fd, json, len);
    close(fd);
  }
}
