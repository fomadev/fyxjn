/*
 * Fixed-size worker thread pool with a bounded queue.
 *
 * Huge JSON payloads (several MB) are parsed on workers so the network
 * event loop never blocks. A full queue rejects work instead of growing
 * without bound (backpressure), and the active-worker limit can be lowered
 * at runtime (Eco-Throttle).
 */
#ifndef FYXJN_POOL_H
#define FYXJN_POOL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*fyxjn_task_fn)(void* arg);
typedef struct fyxjn_pool fyxjn_pool;

typedef struct {
    int threads;
    int queue_capacity;
    int queued;
    int active;
    int concurrency_limit;
    uint64_t completed;
    uint64_t rejected;
} fyxjn_pool_stats;

fyxjn_pool* fyxjn_pool_create(int threads, int queue_capacity); /* threads <= 0: one per CPU */
bool       fyxjn_pool_submit(fyxjn_pool* pool, fyxjn_task_fn fn, void* arg); /* false when full */
void       fyxjn_pool_wait(fyxjn_pool* pool);                            /* Until idle */
void       fyxjn_pool_set_concurrency(fyxjn_pool* pool, int max_active); /* 0 = all threads */
void       fyxjn_pool_stats_get(fyxjn_pool* pool, fyxjn_pool_stats* out);
void       fyxjn_pool_destroy(fyxjn_pool* pool); /* Drains the queue, then joins */

#ifdef __cplusplus
}
#endif

#endif
