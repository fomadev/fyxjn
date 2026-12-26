/* Internal definition of fyxjn_app, shared by the networking sources. */
#ifndef FYXJN_APP_INTERNAL_H
#define FYXJN_APP_INTERNAL_H

#include "../../vendor/mongoose/mongoose.h"

#include "../../include/fyxjn_http.h"
#include "../../include/fyxjn_log.h"
#include "../../include/fyxjn_plugin.h"
#include "../common/thread.h"

typedef struct {
    char* method;
    char* pattern;
    fyxjn_handler h;
    void* user;
    unsigned flags;
    char* summary;
    char* description;
    char* tag;
    fyxjn_value* request_schema;
    fyxjn_value* response_schema;
} fyxjn_route;

typedef struct {
    fyxjn_middleware fn;
    void* user;
} fyxjn_mw;

typedef struct fyxjn_job {
    fyxjn_app* app;
    unsigned long conn_id;
    fyxjn_handler h;
    fyxjn_request req;
    fyxjn_response res;
    uint64_t start_ns;
    bool head;
    bool close_after;
    struct fyxjn_job* next;
} fyxjn_job;

typedef struct {
    void* lib;
    char* path;
    const fyxjn_plugin_meta* meta;
    fyxjn_plugin_shutdown_fn shutdown;
} fyxjn_plugin_slot;

typedef struct {
    fyxjn_app* app;
    fyxjn_timer_fn fn;
    void* user;
} fyxjn_timer_slot;

#define FYXJN_RATE_SLOTS 4096
#define FYXJN_RATE_PROBE 8

typedef struct {
    uint64_t hash;    /* 0 = empty slot */
    double tokens;
    uint64_t last_ms;
} fyxjn_rate_slot;

struct fyxjn_app {
    fyxjn_app_config cfg;
    char* listen_url;
    char* title;
    char* description;
    char* service_version;
    char* heartbeat_url;
    struct mg_mgr mgr;
    struct mg_connection* listener;
    bool listening;
    volatile int stop;
    uint64_t start_ms;

    fyxjn_route* routes;
    int nroutes, route_cap;
    fyxjn_mw* mws;
    int nmws;
    fyxjn_handler fallback;
    void* fallback_user;
    unsigned fallback_flags;

    fyxjn_pool* pool;
    fyxjn_kv* kv;
    fyxjn_metrics* metrics;

    fyxjn_mutex done_lock;
    fyxjn_job* done_head;
    fyxjn_job* done_tail;

    bool tls;
    char* tls_cert;
    size_t tls_cert_len;
    char* tls_key;
    size_t tls_key_len;

    int eco_level;
    int eco_calm_samples;

    fyxjn_plugin_slot* plugins;
    int nplugins;
    fyxjn_timer_slot* timers[32];
    int ntimers;

    fyxjn_host_api host_api;
    void* cluster;  /* fyxjn_cluster*, stopped on destroy */
    void* proxy;    /* Safe-Gate proxy state */

    fyxjn_metric* m_inflight;
    fyxjn_metric* m_duration;
    fyxjn_metric* m_rejected;
    fyxjn_metric* m_parse_errors;
    fyxjn_metric* m_parse_duration;
    fyxjn_metric* m_parsed_bytes;
    fyxjn_metric* m_rate_limited;
    fyxjn_rate_slot* rate; /* Token buckets, event-loop thread only */
};

/* Mongoose logs follow the FyxJn level: debug traces only at TRACE, errors otherwise. */
static inline void fyxjn_sync_mg_log(void) {
    fyxjn_log_level l = fyxjn_log_get_level();
    mg_log_set(l <= FYXJN_LOG_TRACE ? MG_LL_DEBUG : l <= FYXJN_LOG_ERROR ? MG_LL_ERROR : MG_LL_NONE);
}

/* Implemented in plugin.c / cluster.c, used by app.c */
void fyxjn_plugins_unload(fyxjn_app* app);
void fyxjn_host_api_init(fyxjn_app* app);
void fyxjn_cluster_free_internal(void* cluster);
void fyxjn_proxy_free_internal(void* proxy);

#endif
