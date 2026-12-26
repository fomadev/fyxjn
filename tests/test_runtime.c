#include "../include/fyxjn.h"
#include "../include/fyxjn_ipc.h"
#include "../include/fyxjn_kv.h"
#include "../include/fyxjn_metrics.h"
#include "../include/fyxjn_pool.h"
#include "../src/common/thread.h"
#include "test.h"

#include <stdio.h>
#include <stdlib.h>

/* --- Thread pool --- */

typedef struct {
    fyxjn_mutex lock;
    int done;
    double sum;
} pool_ctx;

static pool_ctx g_pool_ctx;

static void parse_task(void* arg) {
    char json[64];
    snprintf(json, sizeof(json), "{\"v\":%d}", (int)(intptr_t)arg);
    fyxjn_result r = fyxjn_parse(json); /* The parser is reentrant */
    fyxjn_mutex_lock(&g_pool_ctx.lock);
    g_pool_ctx.done++;
    g_pool_ctx.sum += fyxjn_get_number(r.root, "v");
    fyxjn_mutex_unlock(&g_pool_ctx.lock);
    fyxjn_free_value(r.root);
}

static void test_pool(void) {
    fyxjn_mutex_init(&g_pool_ctx.lock);
    fyxjn_pool* p = fyxjn_pool_create(4, 256);
    CHECK(p != NULL);
    for (int i = 1; i <= 200; i++) CHECK(fyxjn_pool_submit(p, parse_task, (void*)(intptr_t)i));
    fyxjn_pool_wait(p);
    CHECK(g_pool_ctx.done == 200 && g_pool_ctx.sum == 20100.0);
    fyxjn_pool_set_concurrency(p, 1);
    fyxjn_pool_stats st;
    fyxjn_pool_stats_get(p, &st);
    CHECK(st.threads == 4 && st.concurrency_limit == 1 && st.completed == 200);
    for (int i = 0; i < 10; i++) fyxjn_pool_submit(p, parse_task, (void*)(intptr_t)1);
    fyxjn_pool_destroy(p); /* Drains even while throttled */
    CHECK(g_pool_ctx.done == 210);

    fyxjn_pool* tiny = fyxjn_pool_create(1, 1);
    int rejected = 0;
    for (int i = 0; i < 50; i++) rejected += !fyxjn_pool_submit(tiny, parse_task, (void*)(intptr_t)0);
    fyxjn_pool_destroy(tiny);
    CHECK(rejected > 0); /* Backpressure instead of unbounded growth */
    fyxjn_mutex_destroy(&g_pool_ctx.lock);
}

/* --- Key-value store --- */

static void test_kv(void) {
    fyxjn_kv* kv = fyxjn_kv_create(4);
    fyxjn_value* v = fyxjn_new_object();
    fyxjn_object_set_string(v, "user", "ada");
    CHECK(fyxjn_kv_set(kv, "session:1", v, 0));
    CHECK(fyxjn_kv_set(kv, "session:2", v, 30));
    fyxjn_free_value(v);
    char key[32];
    for (int i = 0; i < 100; i++) {
        snprintf(key, sizeof(key), "k%d", i);
        fyxjn_value* n = fyxjn_new_number(i);
        fyxjn_kv_set(kv, key, n, 0);
        fyxjn_free_value(n);
    }
    CHECK(fyxjn_kv_count(kv) == 102);
    fyxjn_value* got = fyxjn_kv_get(kv, "session:1");
    CHECK(got && !strcmp(fyxjn_get_string(got, "user"), "ada"));
    fyxjn_free_value(got);
    CHECK(fyxjn_kv_ttl(kv, "session:1") == -1);
    CHECK(fyxjn_kv_ttl(kv, "missing") == -2);
    double r;
    CHECK(fyxjn_kv_incr(kv, "hits", 2, &r) && r == 2);
    CHECK(fyxjn_kv_incr(kv, "hits", 3, &r) && r == 5);
    CHECK(!fyxjn_kv_incr(kv, "session:1", 1, &r)); /* Not a number */
    fyxjn_value* keys = fyxjn_kv_keys(kv, "session:");
    CHECK(keys && keys->as.array.count == 2 && !strcmp(keys->as.array.items[0]->as.string, "session:1"));
    fyxjn_free_value(keys);
    fyxjn_sleep_ms(60);
    CHECK(!fyxjn_kv_exists(kv, "session:2")); /* Expired */
    CHECK(fyxjn_kv_del(kv, "k5") && !fyxjn_kv_del(kv, "k5"));

    fyxjn_error err;
    const char* snap = "fyxjn_test_snapshot.json";
    CHECK(fyxjn_kv_save(kv, snap, &err));
    fyxjn_kv* kv2 = fyxjn_kv_create(0);
    CHECK(fyxjn_kv_load(kv2, snap, &err));
    CHECK(fyxjn_kv_count(kv2) == fyxjn_kv_count(kv));
    got = fyxjn_kv_get(kv2, "hits");
    CHECK(got && got->as.number == 5);
    fyxjn_free_value(got);
    remove(snap);
    fyxjn_kv_stats st;
    fyxjn_kv_stats_get(kv, &st);
    CHECK(st.hits >= 1 && st.keys == fyxjn_kv_count(kv));
    fyxjn_kv_destroy(kv2);
    fyxjn_kv_destroy(kv);
}

static void test_kv_wal(void) {
    const char* wal = "fyxjn_test_wal.log";
    const char* snap = "fyxjn_test_snapshot.json.ckpt";
    remove(wal);
    remove(snap);
    fyxjn_error err;
    fyxjn_kv* kv = fyxjn_kv_create(0);
    CHECK(fyxjn_kv_wal_open(kv, wal, false, &err));
    CHECK(fyxjn_kv_wal_replayed(kv) == 0);
    fyxjn_value* v = fyxjn_new_string("ada");
    CHECK(fyxjn_kv_set(kv, "user", v, 0));
    CHECK(fyxjn_kv_set(kv, "gone", v, 0));
    CHECK(fyxjn_kv_set(kv, "short", v, 0));
    fyxjn_free_value(v);
    double r;
    CHECK(fyxjn_kv_incr(kv, "hits", 2, &r) && fyxjn_kv_incr(kv, "hits", 3, &r) && r == 5);
    CHECK(fyxjn_kv_del(kv, "gone"));
    CHECK(fyxjn_kv_expire(kv, "short", 1));
    CHECK(fyxjn_kv_expire(kv, "user", 60000));
    fyxjn_kv_destroy(kv); /* Simulated crash: no snapshot, only the log */
    fyxjn_sleep_ms(5);

    /* Recovery: the log alone rebuilds the state. */
    kv = fyxjn_kv_create(0);
    CHECK(fyxjn_kv_wal_open(kv, wal, false, &err));
    CHECK(fyxjn_kv_wal_replayed(kv) == 8);
    fyxjn_value* got = fyxjn_kv_get(kv, "hits");
    CHECK(got && got->as.number == 5); /* Increments replay as values: no double counting */
    fyxjn_free_value(got);
    got = fyxjn_kv_get(kv, "user");
    CHECK(got && !strcmp(got->as.string, "ada"));
    fyxjn_free_value(got);
    CHECK(fyxjn_kv_ttl(kv, "user") > 0);
    CHECK(!fyxjn_kv_exists(kv, "gone"));
    CHECK(!fyxjn_kv_exists(kv, "short")); /* Expired while "down" */
    fyxjn_kv_destroy(kv);

    /* A torn last record (crash mid-write) is discarded, the rest survives. */
    FILE* f = fopen(wal, "ab");
    CHECK(f != NULL);
    if (f) { fputs("{\"op\":\"set\",\"k\":\"tor", f); fclose(f); }
    kv = fyxjn_kv_create(0);
    CHECK(fyxjn_kv_wal_open(kv, wal, true, &err));
    CHECK(fyxjn_kv_wal_replayed(kv) == 8 && fyxjn_kv_count(kv) == 2);
    v = fyxjn_new_bool(true);
    CHECK(fyxjn_kv_set(kv, "after", v, 0)); /* Appended on a clean line */
    fyxjn_free_value(v);

    /* Checkpoint: snapshot + empty log; snapshot then log restores everything. */
    CHECK(fyxjn_kv_checkpoint(kv, snap, &err));
    v = fyxjn_new_number(7);
    CHECK(fyxjn_kv_set(kv, "late", v, 0));
    fyxjn_free_value(v);
    fyxjn_kv_destroy(kv);
    kv = fyxjn_kv_create(0);
    CHECK(fyxjn_kv_load(kv, snap, &err));
    CHECK(fyxjn_kv_wal_open(kv, wal, false, &err));
    CHECK(fyxjn_kv_wal_replayed(kv) == 1);
    CHECK(fyxjn_kv_exists(kv, "after") && fyxjn_kv_exists(kv, "late") && fyxjn_kv_exists(kv, "hits"));
    fyxjn_kv_clear(kv);
    fyxjn_kv_destroy(kv);
    kv = fyxjn_kv_create(0);
    CHECK(fyxjn_kv_load(kv, snap, &err) && fyxjn_kv_wal_open(kv, wal, false, &err));
    CHECK(fyxjn_kv_count(kv) == 0); /* The logged clear wins over the snapshot */
    fyxjn_kv_destroy(kv);
    remove(wal);
    remove(snap);
}

/* --- Metrics --- */

static void test_metrics(void) {
    fyxjn_metrics* m = fyxjn_metrics_create();
    fyxjn_metric* c = fyxjn_metrics_counter(m, "app_requests_total", "Requests", "route=\"/a\"");
    fyxjn_metric_inc(c);
    fyxjn_metric_add(c, 2);
    fyxjn_metric_add(c, -5); /* Ignored: counters only go up */
    CHECK(fyxjn_metric_value(c) == 3);
    CHECK(fyxjn_metrics_counter(m, "app_requests_total", "Requests", "route=\"/a\"") == c);
    fyxjn_metric_inc(fyxjn_metrics_counter(m, "app_requests_total", "Requests", "route=\"/b\""));
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "app_temp", "Temperature", NULL), 42.5);
    fyxjn_metric* h = fyxjn_metrics_histogram(m, "app_latency_seconds", "Latency", NULL, NULL, 0);
    fyxjn_metric_observe(h, 0.003);
    fyxjn_metric_observe(h, 0.2);
    char* text = fyxjn_metrics_render(m);
    CHECK(text && strstr(text, "# TYPE app_requests_total counter"));
    CHECK(text && strstr(text, "app_requests_total{route=\"/a\"} 3"));
    CHECK(text && strstr(text, "app_requests_total{route=\"/b\"} 1"));
    CHECK(text && strstr(text, "app_temp 42.5"));
    CHECK(text && strstr(text, "app_latency_seconds_bucket{le=\"+Inf\"} 2"));
    CHECK(text && strstr(text, "app_latency_seconds_count 2"));
    free(text);
    char esc[32];
    fyxjn_metrics_escape_label("a\"b", esc, sizeof(esc));
    CHECK_STR(esc, "a\\\"b");
    fyxjn_metrics_destroy(m);

    fyxjn_sys_stats s;
    CHECK(fyxjn_sys_stats_get(&s) && s.cpu_count >= 1 && s.rss_bytes > 0);
}

/* --- IPC --- */

static void test_shm(void) {
    fyxjn_error err;
    char name[32];
    snprintf(name, sizeof(name), "t%llu", (unsigned long long)(fyxjn_now_ns() % 1000000));
    fyxjn_shm* prod = fyxjn_shm_create(name, 128, &err);
    CHECK(prod != NULL);
    if (!prod) { printf("      shm: %s\n", err.message); return; }
    fyxjn_shm* cons = fyxjn_shm_open(name, &err);
    CHECK(cons != NULL);
    if (!cons) { fyxjn_shm_close(prod); return; }
    CHECK(fyxjn_shm_read(cons, NULL) == NULL);
    int written = 0;
    char msg[32];
    for (int i = 0; i < 100; i++) {
        snprintf(msg, sizeof(msg), "{\"seq\":%d}", i);
        if (!fyxjn_shm_write(prod, msg, strlen(msg))) break;
        written++;
    }
    CHECK(written > 0 && written < 100); /* Ring is bounded */
    int read = 0;
    size_t len;
    char* got;
    while ((got = fyxjn_shm_read(cons, &len)) != NULL) {
        snprintf(msg, sizeof(msg), "{\"seq\":%d}", read);
        CHECK(!strcmp(got, msg));
        free(got);
        read++;
    }
    CHECK(read == written);
    /* Wrap-around after draining */
    for (int i = 0; i < 20; i++) {
        CHECK(fyxjn_shm_write(prod, "0123456789", 10));
        got = fyxjn_shm_read(cons, &len);
        CHECK(got && len == 10 && !memcmp(got, "0123456789", 10));
        free(got);
    }
    fyxjn_shm_close(cons);
    fyxjn_shm_close(prod);
}

static void* ipc_server(void* arg) {
    fyxjn_ipc* listener = arg;
    fyxjn_error err;
    fyxjn_ipc* ch = fyxjn_ipc_accept(listener, 5000, &err);
    if (!ch) return NULL;
    fyxjn_value* req = fyxjn_ipc_recv_json(ch, 5000, &err);
    if (req) {
        fyxjn_object_set_bool(req, "pong", true);
        fyxjn_ipc_send_json(ch, req, &err);
        fyxjn_free_value(req);
    }
    fyxjn_ipc_close(ch);
    return NULL;
}

static void test_unix_socket(void) {
    fyxjn_error err;
    char path[64];
    snprintf(path, sizeof(path), "fyxjn_test_%llu.sock", (unsigned long long)(fyxjn_now_ns() % 1000000));
    fyxjn_ipc* listener = fyxjn_ipc_listen(path, &err);
    if (!listener) {
        printf("      unix sockets unavailable here (%s), skipped\n", err.message);
        CHECK(err.code == FYXJN_ERR_UNSUPPORTED || err.code == FYXJN_ERR_IO);
        return;
    }
    fyxjn_thread t;
    CHECK(fyxjn_thread_create(&t, ipc_server, listener));
    fyxjn_ipc* client = fyxjn_ipc_connect(path, &err);
    CHECK(client != NULL);
    if (client) {
        fyxjn_value* ping = fyxjn_new_object();
        fyxjn_object_set_string(ping, "msg", "ping");
        CHECK(fyxjn_ipc_send_json(client, ping, &err));
        fyxjn_free_value(ping);
        fyxjn_value* reply = fyxjn_ipc_recv_json(client, 5000, &err);
        CHECK(reply && fyxjn_get_bool(reply, "pong") && !strcmp(fyxjn_get_string(reply, "msg"), "ping"));
        fyxjn_free_value(reply);
        fyxjn_ipc_close(client);
    }
    fyxjn_thread_join(t);
    fyxjn_ipc_close(listener);
}

void suite_runtime(void) {
    RUN(test_pool);
    RUN(test_kv);
    RUN(test_kv_wal);
    RUN(test_metrics);
    RUN(test_shm);
    RUN(test_unix_socket);
}
