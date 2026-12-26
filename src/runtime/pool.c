#include "../../include/fyxjn_pool.h"
#include "../common/thread.h"

#include <stdlib.h>

typedef struct {
    fyxjn_task_fn fn;
    void* arg;
} task;

struct fyxjn_pool {
    fyxjn_mutex lock;
    fyxjn_cond has_work;
    fyxjn_cond idle;
    fyxjn_thread* threads;
    int nthreads;
    task* queue;
    int cap, head, count;
    int active;
    int limit;
    bool shutdown;
    uint64_t completed, rejected;
};

#if !defined(FYXJN_NO_THREADS)
static void* worker(void* arg) {
    fyxjn_pool* p = arg;
    for (;;) {
        fyxjn_mutex_lock(&p->lock);
        while (!p->shutdown && (p->count == 0 || p->active >= p->limit)) fyxjn_cond_wait(&p->has_work, &p->lock);
        if (p->count == 0 && p->shutdown) {
            fyxjn_mutex_unlock(&p->lock);
            return NULL;
        }
        if (p->active >= p->limit) { /* Shutdown requested while throttled: keep draining */
            fyxjn_mutex_unlock(&p->lock);
            fyxjn_sleep_ms(1);
            continue;
        }
        task t = p->queue[p->head];
        p->head = (p->head + 1) % p->cap;
        p->count--;
        p->active++;
        fyxjn_mutex_unlock(&p->lock);

        t.fn(t.arg);

        fyxjn_mutex_lock(&p->lock);
        p->active--;
        p->completed++;
        if (p->count > 0) fyxjn_cond_signal(&p->has_work);
        if (p->count == 0 && p->active == 0) fyxjn_cond_broadcast(&p->idle);
        fyxjn_mutex_unlock(&p->lock);
    }
}
#endif

fyxjn_pool* fyxjn_pool_create(int threads, int queue_capacity) {
    fyxjn_pool* p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    if (threads <= 0) threads = fyxjn_cpu_count();
    if (queue_capacity <= 0) queue_capacity = 1024;
    p->cap = queue_capacity;
    p->queue = calloc((size_t)queue_capacity, sizeof(task));
    p->threads = calloc((size_t)threads, sizeof(fyxjn_thread));
    if (!p->queue || !p->threads) { free(p->queue); free(p->threads); free(p); return NULL; }
    fyxjn_mutex_init(&p->lock);
    fyxjn_cond_init(&p->has_work);
    fyxjn_cond_init(&p->idle);
    p->limit = threads;
#if !defined(FYXJN_NO_THREADS)
    for (int i = 0; i < threads; i++) {
        if (!fyxjn_thread_create(&p->threads[i], worker, p)) break;
        p->nthreads++;
    }
    if (p->nthreads == 0) { fyxjn_pool_destroy(p); return NULL; }
    p->limit = p->nthreads;
#else
    p->nthreads = 0;
#endif
    return p;
}

bool fyxjn_pool_submit(fyxjn_pool* p, fyxjn_task_fn fn, void* arg) {
    if (!p || !fn) return false;
#if defined(FYXJN_NO_THREADS)
    fn(arg); /* No threads: run inline */
    p->completed++;
    return true;
#else
    fyxjn_mutex_lock(&p->lock);
    if (p->shutdown || p->count == p->cap) {
        p->rejected++;
        fyxjn_mutex_unlock(&p->lock);
        return false;
    }
    p->queue[(p->head + p->count) % p->cap] = (task){fn, arg};
    p->count++;
    fyxjn_cond_signal(&p->has_work);
    fyxjn_mutex_unlock(&p->lock);
    return true;
#endif
}

void fyxjn_pool_wait(fyxjn_pool* p) {
    if (!p) return;
    fyxjn_mutex_lock(&p->lock);
    while (p->count > 0 || p->active > 0) fyxjn_cond_wait(&p->idle, &p->lock);
    fyxjn_mutex_unlock(&p->lock);
}

void fyxjn_pool_set_concurrency(fyxjn_pool* p, int max_active) {
    if (!p) return;
    fyxjn_mutex_lock(&p->lock);
    p->limit = (max_active <= 0 || max_active > p->nthreads) ? p->nthreads : max_active;
    fyxjn_cond_broadcast(&p->has_work);
    fyxjn_mutex_unlock(&p->lock);
}

void fyxjn_pool_stats_get(fyxjn_pool* p, fyxjn_pool_stats* out) {
    if (!p || !out) return;
    fyxjn_mutex_lock(&p->lock);
    out->threads = p->nthreads;
    out->queue_capacity = p->cap;
    out->queued = p->count;
    out->active = p->active;
    out->concurrency_limit = p->limit;
    out->completed = p->completed;
    out->rejected = p->rejected;
    fyxjn_mutex_unlock(&p->lock);
}

void fyxjn_pool_destroy(fyxjn_pool* p) {
    if (!p) return;
    fyxjn_mutex_lock(&p->lock);
    p->shutdown = true;
    p->limit = p->nthreads; /* Lift throttling so the queue drains */
    fyxjn_cond_broadcast(&p->has_work);
    fyxjn_mutex_unlock(&p->lock);
    for (int i = 0; i < p->nthreads; i++) fyxjn_thread_join(p->threads[i]);
    fyxjn_cond_destroy(&p->has_work);
    fyxjn_cond_destroy(&p->idle);
    fyxjn_mutex_destroy(&p->lock);
    free(p->threads);
    free(p->queue);
    free(p);
}
