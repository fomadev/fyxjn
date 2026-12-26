/*
 * Observability: Prometheus-compatible metrics registry and process/system
 * resource monitoring (CPU time, resident memory, load, CPU temperature).
 */
#ifndef FYXJN_METRICS_H
#define FYXJN_METRICS_H

#include <stdint.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fyxjn_metrics fyxjn_metrics;
typedef struct fyxjn_metric fyxjn_metric;
typedef void (*fyxjn_metrics_collector)(fyxjn_metrics* m, void* user);

fyxjn_metrics* fyxjn_metrics_create(void);
void          fyxjn_metrics_destroy(fyxjn_metrics* m);

/*
 * Get-or-create a series. `labels` is the Prometheus label body without
 * braces, e.g. method="GET",route="/api" (NULL or "" for none).
 */
fyxjn_metric* fyxjn_metrics_counter(fyxjn_metrics* m, const char* name, const char* help, const char* labels);
fyxjn_metric* fyxjn_metrics_gauge(fyxjn_metrics* m, const char* name, const char* help, const char* labels);
fyxjn_metric* fyxjn_metrics_histogram(fyxjn_metrics* m, const char* name, const char* help, const char* labels,
                                    const double* buckets, int nbuckets); /* NULL: latency buckets */

void   fyxjn_metric_inc(fyxjn_metric* metric);
void   fyxjn_metric_add(fyxjn_metric* metric, double delta);
void   fyxjn_metric_set(fyxjn_metric* metric, double value);
void   fyxjn_metric_observe(fyxjn_metric* metric, double value);
double fyxjn_metric_value(fyxjn_metric* metric); /* Counter/gauge value, histogram count */

/* Collectors run right before rendering (refresh gauges lazily). */
void  fyxjn_metrics_add_collector(fyxjn_metrics* m, fyxjn_metrics_collector fn, void* user);
char* fyxjn_metrics_render(fyxjn_metrics* m); /* Text exposition format 0.0.4 */

/* Escapes a label value (backslash, quote, newline) into out. */
void fyxjn_metrics_escape_label(const char* value, char* out, size_t out_size);

/* --- Resource monitoring --- */

typedef struct {
    double cpu_seconds;   /* User + system CPU time of this process */
    uint64_t rss_bytes;   /* Resident memory */
    double load1;         /* 1-minute load average, -1 when unavailable */
    double cpu_temp_c;    /* Hottest thermal zone in Celsius, -1 when unavailable */
    int cpu_count;
} fyxjn_sys_stats;

bool fyxjn_sys_stats_get(fyxjn_sys_stats* out);

#ifdef __cplusplus
}
#endif

#endif
