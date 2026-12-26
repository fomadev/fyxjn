#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "app_internal.h"
#include "../../include/fyxjn_log.h"
#include "../common/buf.h"
#include "../core/internal.h"

#include <stdio.h>
#include <string.h>

#define MOD "http"

static void builtin_routes(fyxjn_app* app);

/* --- Configuration --- */

fyxjn_app_config fyxjn_app_config_default(void) {
    fyxjn_app_config c;
    memset(&c, 0, sizeof(c));
    c.listen_url = "http://0.0.0.0:8000";
    c.threads = 0;
    c.queue_capacity = 1024;
    c.max_body_size = 16u * 1024u * 1024u;
    c.parse = fyxjn_parse_options_default();
    c.cors = true;
    c.access_log = true;
    c.enable_metrics = true;
    c.enable_health = true;
    c.enable_docs = true;
    c.title = "FyxJn Micro-service";
    c.description = "API powered by the FyxJn engine";
    c.service_version = FYXJN_VERSION;
    c.ready_queue_ratio = 0.9;
    c.heartbeat_ms = 5000;
    c.idle_timeout_ms = 60000;
    c.security_headers = true;
    c.request_id = true;
    return c;
}

/* --- Metrics collector --- */

static void collect(fyxjn_metrics* m, void* user) {
    fyxjn_app* app = user;
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_uptime_seconds", "Seconds since the service started", NULL),
                    fyxjn_app_uptime(app));
    fyxjn_sys_stats st;
    if (fyxjn_sys_stats_get(&st)) {
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_process_cpu_seconds_total", "User and system CPU time", NULL), st.cpu_seconds);
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_process_resident_memory_bytes", "Resident memory size", NULL), (double)st.rss_bytes);
        if (st.load1 >= 0) fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_system_load1", "1-minute load average", NULL), st.load1);
        if (st.cpu_temp_c >= 0)
            fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_cpu_temperature_celsius", "Hottest thermal zone", NULL), st.cpu_temp_c);
    }
    if (app->pool) {
        fyxjn_pool_stats ps;
        fyxjn_pool_stats_get(app->pool, &ps);
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_pool_threads", "Worker threads", NULL), ps.threads);
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_pool_queue_depth", "Jobs waiting for a worker", NULL), ps.queued);
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_pool_active_workers", "Workers currently busy", NULL), ps.active);
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_pool_concurrency_limit", "Active worker limit (Eco-Throttle)", NULL), ps.concurrency_limit);
        fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_pool_completed_total", "Jobs completed by the pool", NULL), (double)ps.completed);
    }
    fyxjn_kv_stats ks;
    fyxjn_kv_stats_get(app->kv, &ks);
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_kv_keys", "Keys in the embedded store", NULL), (double)ks.keys);
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_kv_hits_total", "Store lookups that found a key", NULL), (double)ks.hits);
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_kv_misses_total", "Store lookups that missed", NULL), (double)ks.misses);
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_eco_throttle_level", "0 normal, 1 throttled, 2 critical", NULL), app->eco_level);
}

/* --- Lifecycle --- */

static char* dup_or_null(const char* s) { return s ? fyxjn_strdup(s) : NULL; }

fyxjn_app* fyxjn_app_create(const fyxjn_app_config* config) {
    fyxjn_app* app = calloc(1, sizeof(*app));
    if (!app) return NULL;
    app->cfg = config ? *config : fyxjn_app_config_default();
    fyxjn_app_config d = fyxjn_app_config_default();
    if (!app->cfg.listen_url) app->cfg.listen_url = d.listen_url;
    if (!app->cfg.max_body_size) app->cfg.max_body_size = d.max_body_size;
    if (app->cfg.queue_capacity <= 0) app->cfg.queue_capacity = d.queue_capacity;
    if (app->cfg.ready_queue_ratio <= 0) app->cfg.ready_queue_ratio = d.ready_queue_ratio;
    if (!app->cfg.title) app->cfg.title = d.title;
    if (!app->cfg.description) app->cfg.description = d.description;
    if (!app->cfg.service_version) app->cfg.service_version = d.service_version;
    /* Own every string so callers may pass temporaries. */
    app->listen_url = dup_or_null(app->cfg.listen_url);
    app->title = dup_or_null(app->cfg.title);
    app->description = dup_or_null(app->cfg.description);
    app->service_version = dup_or_null(app->cfg.service_version);
    app->heartbeat_url = dup_or_null(app->cfg.heartbeat_url);
    app->cfg.listen_url = app->listen_url;
    app->cfg.title = app->title;
    app->cfg.description = app->description;
    app->cfg.service_version = app->service_version;
    app->cfg.heartbeat_url = app->heartbeat_url;
    app->cfg.tls_cert_file = NULL;
    app->cfg.tls_key_file = NULL;
    app->start_ms = fyxjn_now_ms();
    fyxjn_mutex_init(&app->done_lock);
    fyxjn_sync_mg_log();
    mg_mgr_init(&app->mgr);
    app->mgr.userdata = app;

    app->kv = fyxjn_kv_create(256);
    app->metrics = fyxjn_metrics_create();
    if (app->cfg.threads >= 0) app->pool = fyxjn_pool_create(app->cfg.threads, app->cfg.queue_capacity);
    if (!app->kv || !app->metrics) { fyxjn_app_destroy(app); return NULL; }

    if (config && config->tls_cert_file && config->tls_key_file) {
        fyxjn_error err;
        app->tls_cert = fyxjn_read_file(config->tls_cert_file, &app->tls_cert_len, &err);
        if (app->tls_cert) app->tls_key = fyxjn_read_file(config->tls_key_file, &app->tls_key_len, &err);
        if (!app->tls_cert || !app->tls_key) {
            FYXJN_ERROR(MOD, "TLS disabled: %s", err.message);
        } else {
            app->tls = true;
        }
    }

    fyxjn_metrics* m = app->metrics;
    app->m_inflight = fyxjn_metrics_gauge(m, "fyxjn_http_requests_in_flight", "Requests being processed", NULL);
    app->m_duration = fyxjn_metrics_histogram(m, "fyxjn_http_request_duration_seconds", "HTTP request latency", NULL, NULL, 0);
    app->m_rejected = fyxjn_metrics_counter(m, "fyxjn_http_rejected_total", "Requests rejected because the worker queue was full", NULL);
    app->m_parse_errors = fyxjn_metrics_counter(m, "fyxjn_json_parse_errors_total", "Request bodies that failed to parse", NULL);
    app->m_parse_duration = fyxjn_metrics_histogram(m, "fyxjn_json_parse_duration_seconds", "Time spent parsing request JSON", NULL, NULL, 0);
    app->m_parsed_bytes = fyxjn_metrics_counter(m, "fyxjn_json_parsed_bytes_total", "Bytes of request JSON parsed", NULL);
    app->m_rate_limited = fyxjn_metrics_counter(m, "fyxjn_http_rate_limited_total", "Requests rejected by the rate limiter", NULL);
    if (app->cfg.rate_limit_rps > 0) {
        if (app->cfg.rate_limit_burst <= 0) {
            double b = app->cfg.rate_limit_rps * 2;
            app->cfg.rate_limit_burst = b < 1 ? 1 : b > 1e6 ? 1000000 : (int)b;
        }
        app->rate = calloc(FYXJN_RATE_SLOTS, sizeof(fyxjn_rate_slot));
        if (!app->rate) { fyxjn_app_destroy(app); return NULL; }
    }
    char labels[160];
    snprintf(labels, sizeof(labels), "version=\"%s\",simd=\"%s\"", FYXJN_VERSION, fyxjn_simd_backend());
    fyxjn_metric_set(fyxjn_metrics_gauge(m, "fyxjn_build_info", "FyxJn build information", labels), 1);
    fyxjn_metrics_add_collector(m, collect, app);

    fyxjn_host_api_init(app);
    builtin_routes(app);
    return app;
}

static void free_request(fyxjn_request* req) {
    free(req->storage_);
    fyxjn_free_value(req->json_);
    req->storage_ = NULL;
    req->json_ = NULL;
}

static void drain_done(fyxjn_app* app, bool send);

void fyxjn_app_destroy(fyxjn_app* app) {
    if (!app) return;
    fyxjn_pool_destroy(app->pool); /* Finishes queued jobs before the manager goes away */
    app->pool = NULL;
    drain_done(app, false);
    mg_mgr_free(&app->mgr);
    if (app->cluster) fyxjn_cluster_free_internal(app->cluster); /* After its socket and timer are gone */
    for (int i = 0; i < app->ntimers; i++) free(app->timers[i]);
    for (int i = 0; i < app->nroutes; i++) {
        fyxjn_route* r = &app->routes[i];
        free(r->method);
        free(r->pattern);
        free(r->summary);
        free(r->description);
        free(r->tag);
        fyxjn_free_value(r->request_schema);
        fyxjn_free_value(r->response_schema);
    }
    free(app->routes);
    free(app->mws);
    if (app->proxy) fyxjn_proxy_free_internal(app->proxy);
    fyxjn_plugins_unload(app);
    fyxjn_kv_destroy(app->kv);
    fyxjn_metrics_destroy(app->metrics);
    free(app->tls_cert);
    free(app->tls_key);
    free(app->listen_url);
    free(app->title);
    free(app->description);
    free(app->service_version);
    free(app->heartbeat_url);
    free(app->rate);
    fyxjn_mutex_destroy(&app->done_lock);
    free(app);
}

/* --- Registration --- */

static fyxjn_value* parse_schema(const char* text) {
    if (!text) return NULL;
    fyxjn_result r = fyxjn_parse(text);
    if (!r.is_valid) FYXJN_WARN(MOD, "ignoring invalid OpenAPI schema: %s", r.error.message);
    return r.root;
}

bool fyxjn_app_route_ex(fyxjn_app* app, const char* method, const char* pattern, fyxjn_handler h, void* user,
                       unsigned flags, const fyxjn_route_doc* doc) {
    if (!app || !method || !pattern || !h || pattern[0] != '/') return false;
    if (app->nroutes == app->route_cap) {
        int ncap = app->route_cap ? app->route_cap * 2 : 16;
        fyxjn_route* g = realloc(app->routes, sizeof(fyxjn_route) * (size_t)ncap);
        if (!g) return false;
        app->routes = g;
        app->route_cap = ncap;
    }
    fyxjn_route* r = &app->routes[app->nroutes];
    memset(r, 0, sizeof(*r));
    r->method = fyxjn_strdup(method);
    r->pattern = fyxjn_strdup(pattern);
    if (!r->method || !r->pattern) { free(r->method); free(r->pattern); return false; }
    for (char* p = r->method; *p; p++)
        if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
    r->h = h;
    r->user = user;
    r->flags = flags;
    if (doc) {
        r->summary = dup_or_null(doc->summary);
        r->description = dup_or_null(doc->description);
        r->tag = dup_or_null(doc->tag);
        r->request_schema = parse_schema(doc->request_schema);
        r->response_schema = parse_schema(doc->response_schema);
    }
    app->nroutes++;
    return true;
}

bool fyxjn_app_route(fyxjn_app* app, const char* method, const char* pattern, fyxjn_handler h, void* user) {
    return fyxjn_app_route_ex(app, method, pattern, h, user, 0, NULL);
}

void fyxjn_app_use(fyxjn_app* app, fyxjn_middleware mw, void* user) {
    if (!app || !mw) return;
    fyxjn_mw* g = realloc(app->mws, sizeof(fyxjn_mw) * (size_t)(app->nmws + 1));
    if (!g) return;
    app->mws = g;
    app->mws[app->nmws].fn = mw;
    app->mws[app->nmws].user = user;
    app->nmws++;
}

void fyxjn_app_set_fallback(fyxjn_app* app, fyxjn_handler h, void* user, unsigned flags) {
    if (!app) return;
    app->fallback = h;
    app->fallback_user = user;
    app->fallback_flags = flags;
}

static void timer_trampoline(void* arg) {
    fyxjn_timer_slot* t = arg;
    t->fn(t->app, t->user);
}

bool fyxjn_app_add_timer(fyxjn_app* app, unsigned period_ms, fyxjn_timer_fn fn, void* user) {
    if (!app || !fn || !period_ms || app->ntimers >= (int)(sizeof(app->timers) / sizeof(app->timers[0]))) return false;
    fyxjn_timer_slot* t = malloc(sizeof(*t));
    if (!t) return false;
    t->app = app;
    t->fn = fn;
    t->user = user;
    app->timers[app->ntimers++] = t;
    mg_timer_add(&app->mgr, period_ms, MG_TIMER_REPEAT, timer_trampoline, t);
    return true;
}

/* --- Accessors --- */

fyxjn_metrics* fyxjn_app_metrics(fyxjn_app* app) { return app ? app->metrics : NULL; }
fyxjn_kv* fyxjn_app_kv(fyxjn_app* app) { return app ? app->kv : NULL; }
fyxjn_pool* fyxjn_app_pool(fyxjn_app* app) { return app ? app->pool : NULL; }
const fyxjn_app_config* fyxjn_app_config_get(const fyxjn_app* app) { return app ? &app->cfg : NULL; }
double fyxjn_app_uptime(const fyxjn_app* app) { return app ? (double)(fyxjn_now_ms() - app->start_ms) / 1000.0 : 0; }
int fyxjn_app_eco_level(const fyxjn_app* app) { return app ? app->eco_level : 0; }

int fyxjn_app_port(const fyxjn_app* app) {
    if (!app || !app->listener) return 0;
    return (int)mg_ntohs(app->listener->loc.port);
}

/* --- Responses --- */

static const char* status_text(int s) {
    switch (s) {
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 304: return "Not Modified";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 411: return "Length Required";
        case 413: return "Payload Too Large";
        case 415: return "Unsupported Media Type";
        case 422: return "Unprocessable Entity";
        case 429: return "Too Many Requests";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        default: return s < 300 ? "OK" : s < 400 ? "Redirect" : s < 500 ? "Client Error" : "Server Error";
    }
}

static void send_response(fyxjn_app* app, struct mg_connection* c, const fyxjn_request* req, fyxjn_response* res,
                          bool head) {
    if (res->status == 0) res->status = res->body_len ? 200 : 204;
    bool has_body = res->status != 204 && res->status != 304;
    mg_printf(c, "HTTP/1.1 %d %s\r\n", res->status, status_text(res->status));
    if (has_body) {
        mg_printf(c, "Content-Type: %s\r\nContent-Length: %lu\r\n",
                  res->content_type[0] ? res->content_type : "application/octet-stream", (unsigned long)res->body_len);
    }
    mg_printf(c, "Server: FyxJn/%s\r\n", FYXJN_VERSION);
    if (app->cfg.cors) mg_printf(c, "Access-Control-Allow-Origin: *\r\n");
    if (app->cfg.security_headers) {
        mg_printf(c, "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n");
        if (app->tls) mg_printf(c, "Strict-Transport-Security: max-age=31536000\r\n");
    }
    if (req && req->request_id_[0]) {
        mg_printf(c, "X-Request-Id: %s\r\n", req->request_id_);
        mg_printf(c, "traceparent: 00-%s-%s-01\r\n", req->trace_id_, req->span_id_);
    }
    mg_printf(c, "%s\r\n", res->headers);
    if (has_body && !head && res->body_len) mg_send(c, res->body, res->body_len);
}

static void finish_request(fyxjn_app* app, fyxjn_request* req, fyxjn_response* res, uint64_t start_ns) {
    double secs = (double)(fyxjn_now_ns() - start_ns) / 1e9;
    fyxjn_metric_observe(app->m_duration, secs);
    fyxjn_metric_add(app->m_inflight, -1);
    char route[160], labels[256];
    fyxjn_metrics_escape_label(req->route && *req->route ? req->route : "unmatched", route, sizeof(route));
    snprintf(labels, sizeof(labels), "method=\"%s\",route=\"%s\",status=\"%d\"", req->method, route, res->status);
    fyxjn_metric_inc(fyxjn_metrics_counter(app->metrics, "fyxjn_http_requests_total", "HTTP requests by route and status", labels));
    if (app->cfg.access_log) {
        fyxjn_log_set_context(req->request_id_, req->trace_id_);
        FYXJN_INFO(MOD, "%s %s %d %.3fms %luB", req->method, req->path, res->status, secs * 1000.0, (unsigned long)res->body_len);
        fyxjn_log_set_context(NULL, NULL);
    }
    free_request(req);
    free(res->body);
    res->body = NULL;
}

/* --- Async completion --- */

static void job_run(void* arg) {
    fyxjn_job* j = arg;
    fyxjn_log_set_context(j->req.request_id_, j->req.trace_id_);
    j->h(&j->req, &j->res);
    fyxjn_log_set_context(NULL, NULL);
    fyxjn_app* app = j->app;
    fyxjn_mutex_lock(&app->done_lock);
    j->next = NULL;
    if (app->done_tail) app->done_tail->next = j;
    else app->done_head = j;
    app->done_tail = j;
    fyxjn_mutex_unlock(&app->done_lock);
    if (app->listening) mg_wakeup(&app->mgr, j->conn_id, "1", 1); /* Wake the event loop */
}

static void drain_done(fyxjn_app* app, bool send) {
    fyxjn_mutex_lock(&app->done_lock);
    fyxjn_job* j = app->done_head;
    app->done_head = app->done_tail = NULL;
    fyxjn_mutex_unlock(&app->done_lock);
    while (j) {
        fyxjn_job* next = j->next;
        struct mg_connection* c = NULL;
        if (send)
            for (c = app->mgr.conns; c && c->id != j->conn_id; c = c->next) {}
        if (c) c->data[1] = 0; /* No longer busy: the idle timeout applies again */
        if (c && !c->is_closing) {
            send_response(app, c, &j->req, &j->res, j->head);
            c->is_resp = 0; /* Let Mongoose parse the next pipelined request */
            if (j->close_after) c->is_draining = 1;
        }
        finish_request(app, &j->req, &j->res, j->start_ns);
        free(j);
        j = next;
    }
}

/* --- Request dispatch --- */

/* Copies a Mongoose string (whose buffer may be NULL when empty) and NUL-terminates it. */
static const char* copy_mg_str(char** cursor, struct mg_str v) {
    char* dst = *cursor;
    if (v.len) memcpy(dst, v.buf, v.len);
    dst[v.len] = '\0';
    *cursor = dst + v.len + 1;
    return dst;
}

static bool build_request(fyxjn_app* app, struct mg_connection* c, struct mg_http_message* hm, fyxjn_request* req) {
    memset(req, 0, sizeof(*req));
    req->app = app;
    int nh = 0;
    size_t hsize = 0;
    while (nh < MG_MAX_HTTP_HEADERS && nh < FYXJN_MAX_HEADERS && hm->headers[nh].name.len) {
        hsize += hm->headers[nh].name.len + hm->headers[nh].value.len + 2;
        nh++;
    }
    size_t total = hm->method.len + hm->uri.len + hm->query.len + hm->body.len + hsize + 4 + 64;
    char* s = malloc(total);
    if (!s) return false;
    req->storage_ = s;

    req->method = copy_mg_str(&s, hm->method);

    int n = hm->uri.len ? mg_url_decode(hm->uri.buf, hm->uri.len, s, hm->uri.len + 1, 0) : 0;
    if (n < 0) { memcpy(s, hm->uri.buf, hm->uri.len); n = (int)hm->uri.len; }
    s[n] = '\0';
    req->path = s;
    s += hm->uri.len + 1;

    req->query = copy_mg_str(&s, hm->query);
    req->body = copy_mg_str(&s, hm->body);
    req->body_len = hm->body.len;

    for (int i = 0; i < nh; i++) {
        req->headers[i].name = copy_mg_str(&s, hm->headers[i].name);
        req->headers[i].value = copy_mg_str(&s, hm->headers[i].value);
    }
    req->header_count = nh;
    mg_snprintf(s, 64, "%M", mg_print_ip, &c->rem);
    req->remote_addr = s;
    req->route = "";
    return true;
}

/* --- Request correlation (X-Request-Id, W3C Trace Context) --- */

static void random_hex(char* out, size_t digits) {
    static const char hex[] = "0123456789abcdef";
    unsigned char rnd[32];
    size_t bytes = (digits + 1) / 2;
    if (bytes > sizeof(rnd)) bytes = sizeof(rnd);
    mg_random(rnd, bytes);
    for (size_t i = 0; i < digits && i / 2 < bytes; i++) out[i] = hex[(rnd[i / 2] >> ((i & 1) ? 0 : 4)) & 0xF];
    out[digits] = '\0';
}

static bool is_lower_hex(const char* s, size_t n) {
    bool nonzero = false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
        nonzero |= ch != '0';
    }
    return nonzero; /* All-zero ids are invalid per the W3C spec */
}

static void assign_ids(fyxjn_request* req) {
    const char* rid = fyxjn_req_header(req, "X-Request-Id");
    size_t n = rid ? strlen(rid) : 0;
    bool ok = n > 0 && n <= 64;
    for (size_t i = 0; ok && i < n; i++) {
        char ch = rid[i];
        ok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-' ||
             ch == '_' || ch == '.' || ch == ':';
    }
    if (ok) memcpy(req->request_id_, rid, n + 1);
    else random_hex(req->request_id_, 32);

    /* traceparent: 00-<32 hex trace-id>-<16 hex parent-id>-<2 hex flags> */
    const char* tp = fyxjn_req_header(req, "traceparent");
    if (tp && strlen(tp) >= 55 && tp[0] == '0' && tp[1] == '0' && tp[2] == '-' && tp[35] == '-' && tp[52] == '-' &&
        is_lower_hex(tp + 3, 32) && is_lower_hex(tp + 36, 16)) {
        memcpy(req->trace_id_, tp + 3, 32);
        req->trace_id_[32] = '\0';
    } else {
        random_hex(req->trace_id_, 32);
    }
    random_hex(req->span_id_, 16);
}

/* --- Rate limiting (token bucket per client) --- */

static uint64_t rate_hash(const char* kind, const char* key) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (const char* p = kind; *p; p++) { h ^= (unsigned char)*p; h *= 0x100000001b3ULL; }
    for (const char* p = key; *p; p++) { h ^= (unsigned char)*p; h *= 0x100000001b3ULL; }
    return h ? h : 1;
}

/* Returns 0 when the request may proceed, otherwise the seconds to wait. */
static int rate_check(fyxjn_app* app, const fyxjn_request* req) {
    const char* key = fyxjn_req_header(req, "X-API-Key");
    uint64_t h = key && *key ? rate_hash("k:", key) : rate_hash("ip:", req->remote_addr);
    uint64_t now = fyxjn_now_ms();
    double rps = app->cfg.rate_limit_rps, burst = app->cfg.rate_limit_burst;
    size_t base = (size_t)(h % FYXJN_RATE_SLOTS);
    fyxjn_rate_slot* slot = NULL;
    fyxjn_rate_slot* victim = NULL;
    for (size_t k = 0; k < FYXJN_RATE_PROBE; k++) {
        fyxjn_rate_slot* s = &app->rate[(base + k) % FYXJN_RATE_SLOTS];
        if (s->hash == h) { slot = s; break; }
        if (!victim || (victim->hash != 0 && (s->hash == 0 || s->last_ms < victim->last_ms))) victim = s;
    }
    if (!slot) { /* New client: take an empty or the least recently used slot */
        slot = victim;
        slot->hash = h;
        slot->tokens = burst;
        slot->last_ms = now;
    }
    slot->tokens += (double)(now - slot->last_ms) / 1000.0 * rps;
    if (slot->tokens > burst) slot->tokens = burst;
    slot->last_ms = now;
    if (slot->tokens >= 1.0) {
        slot->tokens -= 1.0;
        return 0;
    }
    int wait = (int)((1.0 - slot->tokens) / rps + 0.999);
    return wait < 1 ? 1 : wait;
}

static bool rate_exempt(const char* path) {
    return strcmp(path, "/health") == 0 || strcmp(path, "/ready") == 0 || strcmp(path, "/metrics") == 0;
}

static bool method_matches(const char* route_method, const char* method) {
    if (strcmp(route_method, "*") == 0 || strcmp(route_method, method) == 0) return true;
    return strcmp(method, "HEAD") == 0 && strcmp(route_method, "GET") == 0;
}

static void handle_request(fyxjn_app* app, struct mg_connection* c, struct mg_http_message* hm) {
    uint64_t start = fyxjn_now_ns();
    fyxjn_metric_add(app->m_inflight, 1);
    fyxjn_request req;
    fyxjn_response res;
    memset(&res, 0, sizeof(res));
    if (!build_request(app, c, hm, &req)) {
        mg_http_reply(c, 500, "", "");
        fyxjn_metric_add(app->m_inflight, -1);
        return;
    }
    bool head = strcmp(req.method, "HEAD") == 0;
    if (app->cfg.request_id) assign_ids(&req);
    fyxjn_log_set_context(req.request_id_, req.trace_id_);
    struct mg_str* conn_hdr = mg_http_get_header(hm, "Connection");
    bool close_after = conn_hdr && mg_strcasecmp(*conn_hdr, mg_str("close")) == 0;

    fyxjn_handler h = NULL;
    unsigned flags = 0;

    if (app->cfg.cors && strcmp(req.method, "OPTIONS") == 0) {
        res.status = 204;
        fyxjn_res_header(&res, "Access-Control-Allow-Methods", "GET, POST, PUT, PATCH, DELETE, OPTIONS");
        fyxjn_res_header(&res, "Access-Control-Allow-Headers", "Content-Type, Authorization, X-Requested-With");
        fyxjn_res_header(&res, "Access-Control-Max-Age", "86400");
        goto respond;
    }
    if (app->rate && !rate_exempt(req.path)) {
        int wait = rate_check(app, &req);
        if (wait) {
            char ra[16];
            snprintf(ra, sizeof(ra), "%d", wait);
            fyxjn_metric_inc(app->m_rate_limited);
            fyxjn_res_header(&res, "Retry-After", ra);
            fyxjn_res_error(&res, 429, "rate_limited", "too many requests, retry later");
            goto respond;
        }
    }
    for (int i = 0; i < app->nmws; i++)
        if (!app->mws[i].fn(&req, &res, app->mws[i].user)) goto respond;

    bool path_matched = false;
    char allow[128] = "";
    for (int i = 0; i < app->nroutes; i++) {
        fyxjn_route* r = &app->routes[i];
        if (!fyxjn_route_match(r->pattern, req.path, &req)) continue;
        if (method_matches(r->method, req.method)) {
            h = r->h;
            flags = r->flags;
            req.user = r->user;
            req.route = r->pattern;
            break;
        }
        path_matched = true;
        if (strlen(allow) + strlen(r->method) + 3 < sizeof(allow)) {
            if (allow[0]) strcat(allow, ", ");
            strcat(allow, r->method);
        }
    }
    if (!h) {
        req.param_count = 0;
        if (path_matched) {
            fyxjn_res_header(&res, "Allow", allow);
            fyxjn_res_error(&res, 405, "method_not_allowed", "method not allowed for this route");
            goto respond;
        }
        if (!app->fallback) {
            fyxjn_res_error(&res, 404, "not_found", "no route matches this path");
            goto respond;
        }
        h = app->fallback;
        flags = app->fallback_flags;
        req.user = app->fallback_user;
    }

    if ((flags & FYXJN_ROUTE_ASYNC) && app->pool) {
        fyxjn_job* j = calloc(1, sizeof(*j));
        if (j) {
            j->app = app;
            j->conn_id = c->id;
            j->h = h;
            j->req = req;
            j->res = res;
            j->start_ns = start;
            j->head = head;
            j->close_after = close_after;
            /* Param/route pointers reference the request itself: re-point them into the copy. */
            for (int i = 0; i < j->req.param_count; i++) {
                j->req.params[i].name = j->req.params_buf_ + (req.params[i].name - req.params_buf_);
                j->req.params[i].value = j->req.params_buf_ + (req.params[i].value - req.params_buf_);
            }
            if (fyxjn_pool_submit(app->pool, job_run, j)) { /* Response sent from drain_done() */
                c->data[1] = 'B'; /* Busy: exempt from the idle timeout */
                fyxjn_log_set_context(NULL, NULL);
                return;
            }
            free(j);
        }
        fyxjn_metric_inc(app->m_rejected);
        fyxjn_res_header(&res, "Retry-After", "1");
        fyxjn_res_error(&res, 503, "overloaded", "the worker queue is full, retry later");
        goto respond;
    }
    h(&req, &res);

respond:
    send_response(app, c, &req, &res, head);
    c->is_resp = 0;
    if (close_after) c->is_draining = 1;
    fyxjn_log_set_context(NULL, NULL);
    finish_request(app, &req, &res, start);
}

/* Connection bookkeeping in c->data: [0] 'X' = 413 already sent, [1] 'B' = async
 * job in flight, bytes 8..15 = last activity (monotonic ms). */
static void touch(struct mg_connection* c) {
    uint64_t now = fyxjn_now_ms();
    memcpy(c->data + 8, &now, sizeof(now));
}

static void http_fn(struct mg_connection* c, int ev, void* ev_data);

static void idle_sweep(fyxjn_app* app, void* user) {
    (void)user;
    uint64_t now = fyxjn_now_ms();
    for (struct mg_connection* c = app->mgr.conns; c; c = c->next) {
        if (c->fn != http_fn || c->is_listening || c->is_closing || c->data[1] == 'B') continue;
        uint64_t last;
        memcpy(&last, c->data + 8, sizeof(last));
        if (last && now - last > (uint64_t)app->cfg.idle_timeout_ms) {
            FYXJN_DEBUG(MOD, "closing idle connection %lu", c->id);
            c->is_closing = 1;
        }
    }
}

static void http_fn(struct mg_connection* c, int ev, void* ev_data) {
    fyxjn_app* app = c->fn_data;
    if (ev == MG_EV_ACCEPT || ev == MG_EV_READ || ev == MG_EV_WRITE) touch(c);
    if (ev == MG_EV_ACCEPT && app->tls) {
        struct mg_tls_opts opts;
        memset(&opts, 0, sizeof(opts));
        opts.cert = mg_str_n(app->tls_cert, app->tls_cert_len);
        opts.key = mg_str_n(app->tls_key, app->tls_key_len);
        mg_tls_init(c, &opts);
    } else if (ev == MG_EV_HTTP_HDRS) {
        struct mg_http_message* hm = ev_data;
        struct mg_str* cl = mg_http_get_header(hm, "Content-Length");
        if (cl && c->data[0] != 'X') {
            unsigned long long n = 0;
            for (size_t i = 0; i < cl->len && cl->buf[i] >= '0' && cl->buf[i] <= '9'; i++) n = n * 10 + (unsigned)(cl->buf[i] - '0');
            if (n > app->cfg.max_body_size) {
                c->data[0] = 'X'; /* Reply only once */
                mg_http_reply(c, 413, "Content-Type: application/json\r\nConnection: close\r\n",
                              "{\"error\":\"payload_too_large\",\"message\":\"body exceeds %lu bytes\",\"status\":413}",
                              (unsigned long)app->cfg.max_body_size);
                c->is_draining = 1;
            }
        }
    } else if (ev == MG_EV_HTTP_MSG && c->data[0] != 'X') {
        handle_request(app, c, ev_data);
    }
}

/* --- Eco-Throttle and heartbeat --- */

typedef struct {
    char* url;
    char* body;
} heartbeat_job;

static void heartbeat_send(void* arg) {
    heartbeat_job* hb = arg;
    fyxjn_http_options o;
    memset(&o, 0, sizeof(o));
    o.method = "POST";
    o.url = hb->url;
    o.body = hb->body;
    o.body_len = strlen(hb->body);
    o.timeout_ms = 3000;
    fyxjn_http_response resp;
    fyxjn_error err;
    if (!fyxjn_http_request(&o, &resp, &err)) FYXJN_DEBUG("heartbeat", "delivery failed: %s", err.message);
    fyxjn_http_response_free(&resp);
    free(hb->url);
    free(hb->body);
    free(hb);
}

static void heartbeat_tick(fyxjn_app* app, void* user) {
    (void)user;
    fyxjn_kv_sweep(app->kv);
    fyxjn_sys_stats st;
    fyxjn_sys_stats_get(&st);
    int level = 0;
    if (app->cfg.eco_temp_c > 0 && st.cpu_temp_c >= app->cfg.eco_temp_c)
        level = st.cpu_temp_c >= app->cfg.eco_temp_c + 10 ? 2 : 1;
    if (app->cfg.eco_load > 0 && st.load1 >= 0) {
        double per_cpu = st.load1 / (st.cpu_count > 0 ? st.cpu_count : 1);
        int l = per_cpu >= app->cfg.eco_load * 1.5 ? 2 : per_cpu >= app->cfg.eco_load ? 1 : 0;
        if (l > level) level = l;
    }
    /* Hysteresis: step down only after three calm samples in a row. */
    if (level < app->eco_level && ++app->eco_calm_samples < 3) level = app->eco_level;
    if (level >= app->eco_level) app->eco_calm_samples = 0;
    if (level != app->eco_level) {
        int threads = 0;
        if (app->pool) {
            fyxjn_pool_stats ps;
            fyxjn_pool_stats_get(app->pool, &ps);
            threads = level == 0 ? 0 : level == 1 ? (ps.threads / 2 > 0 ? ps.threads / 2 : 1) : 1;
            fyxjn_pool_set_concurrency(app->pool, threads);
        }
        FYXJN_WARN("eco", "Eco-Throttle level %d -> %d (temp %.1fC, load %.2f, workers %s)", app->eco_level, level,
                  st.cpu_temp_c, st.load1, threads ? "limited" : "all");
        app->eco_level = level;
        app->eco_calm_samples = 0;
    }
    FYXJN_DEBUG("heartbeat", "uptime %.0fs rss %lluB load %.2f eco %d", fyxjn_app_uptime(app),
               (unsigned long long)st.rss_bytes, st.load1, app->eco_level);
    if (app->heartbeat_url && app->pool) {
        fyxjn_value* o = fyxjn_new_object();
        fyxjn_object_set_string(o, "service", app->title);
        fyxjn_object_set_string(o, "version", app->service_version);
        fyxjn_object_set_string(o, "engine", FYXJN_VERSION);
        fyxjn_object_set_number(o, "uptime_s", fyxjn_app_uptime(app));
        fyxjn_object_set_number(o, "rss_bytes", (double)st.rss_bytes);
        fyxjn_object_set_number(o, "load1", st.load1);
        fyxjn_object_set_number(o, "eco_level", app->eco_level);
        heartbeat_job* hb = calloc(1, sizeof(*hb));
        if (hb) {
            hb->url = fyxjn_strdup(app->heartbeat_url);
            hb->body = fyxjn_serialize(o);
            if (!hb->url || !hb->body || !fyxjn_pool_submit(app->pool, heartbeat_send, hb)) {
                free(hb->url);
                free(hb->body);
                free(hb);
            }
        }
        fyxjn_free_value(o);
    }
}

/* --- Event loop --- */

bool fyxjn_app_listen(fyxjn_app* app, fyxjn_error* err) {
    fyxjn_error_clear(err);
    if (!app) { fyxjn_error_set(err, FYXJN_ERR_NULL_INPUT, NULL); return false; }
    if (app->listening) return true;
    if (!mg_wakeup_init(&app->mgr)) FYXJN_WARN(MOD, "mg_wakeup_init failed: async responses rely on polling");
    app->listener = mg_http_listen(&app->mgr, app->listen_url, http_fn, app);
    if (!app->listener) {
        fyxjn_error_set(err, FYXJN_ERR_NETWORK, "cannot listen on %s", app->listen_url);
        return false;
    }
    app->listening = true;
    if (app->cfg.heartbeat_ms > 0) fyxjn_app_add_timer(app, (unsigned)app->cfg.heartbeat_ms, heartbeat_tick, NULL);
    if (app->cfg.idle_timeout_ms > 0) {
        unsigned period = app->cfg.idle_timeout_ms < 4000 ? (unsigned)app->cfg.idle_timeout_ms / 4 + 1 : 1000;
        fyxjn_app_add_timer(app, period, idle_sweep, NULL);
    }
    FYXJN_INFO(MOD, "listening on %s (port %d, %s, %d routes)", app->listen_url, fyxjn_app_port(app),
              app->tls ? "TLS" : "plain HTTP", app->nroutes);
    return true;
}

void fyxjn_app_poll(fyxjn_app* app, int timeout_ms) {
    if (!app) return;
    mg_mgr_poll(&app->mgr, timeout_ms);
    drain_done(app, true);
}

int fyxjn_app_run(fyxjn_app* app) {
    if (!app) return 1;
    if (!app->listening) {
        fyxjn_error err;
        if (!fyxjn_app_listen(app, &err)) {
            FYXJN_ERROR(MOD, "%s", err.message);
            return 1;
        }
    }
    while (!app->stop) fyxjn_app_poll(app, 100);
    FYXJN_INFO(MOD, "shutting down");
    if (app->listener) app->listener->is_closing = 1; /* Stop accepting, then drain */
    app->listener = NULL;
    if (app->pool) fyxjn_pool_wait(app->pool);
    for (int i = 0; i < 5; i++) fyxjn_app_poll(app, 10); /* Flush pending responses */
    return 0;
}

void fyxjn_app_stop(fyxjn_app* app) {
    if (app) app->stop = 1;
}

/* --- OpenAPI --- */

static fyxjn_value* json_schema_or(const fyxjn_value* s, const char* fallback_type) {
    if (s) return fyxjn_clone(s);
    fyxjn_value* o = fyxjn_new_object();
    if (o && fallback_type) fyxjn_object_set_string(o, "type", fallback_type);
    return o;
}

char* fyxjn_app_openapi(fyxjn_app* app) {
    if (!app) return NULL;
    fyxjn_value* doc = fyxjn_new_object();
    fyxjn_object_set_string(doc, "openapi", "3.0.3");
    fyxjn_value* info = fyxjn_new_object();
    fyxjn_object_set_string(info, "title", app->title);
    fyxjn_object_set_string(info, "version", app->service_version);
    fyxjn_object_set_string(info, "description", app->description);
    fyxjn_object_set(doc, "info", info);
    fyxjn_value* paths = fyxjn_new_object();
    for (int i = 0; i < app->nroutes; i++) {
        fyxjn_route* r = &app->routes[i];
        fyxjn_buf p;
        fyxjn_buf_init(&p, 64);
        fyxjn_value* params = fyxjn_new_array();
        for (const char* s = r->pattern; *s;) {
            if (*s == ':' || *s == '*') {
                const char* name = *s == '*' ? "wildcard" : s + 1;
                size_t n = 8;
                if (*s == ':') {
                    const char* e = name;
                    while (*e && *e != '/') e++;
                    n = (size_t)(e - name);
                    s = e;
                } else {
                    s++;
                }
                fyxjn_buf_putc(&p, '{');
                fyxjn_buf_append(&p, name, n);
                fyxjn_buf_putc(&p, '}');
                fyxjn_value* prm = fyxjn_new_object();
                fyxjn_value* nm = fyxjn_new_stringn(name, n);
                fyxjn_object_set(prm, "name", nm);
                fyxjn_object_set_string(prm, "in", "path");
                fyxjn_object_set_bool(prm, "required", true);
                fyxjn_object_set(prm, "schema", json_schema_or(NULL, "string"));
                fyxjn_array_push(params, prm);
            } else {
                fyxjn_buf_putc(&p, *s++);
            }
        }
        char* path = fyxjn_buf_detach(&p, NULL);
        fyxjn_value* item = fyxjn_object_detach(paths, path);
        if (!item) item = fyxjn_new_object();
        fyxjn_value* op = fyxjn_new_object();
        fyxjn_object_set_string(op, "summary", r->summary ? r->summary : r->pattern);
        if (r->description) fyxjn_object_set_string(op, "description", r->description);
        fyxjn_value* tags = fyxjn_new_array();
        fyxjn_array_push(tags, fyxjn_new_string(r->tag ? r->tag : "default"));
        fyxjn_object_set(op, "tags", tags);
        if (params->as.array.count) fyxjn_object_set(op, "parameters", params);
        else fyxjn_free_value(params);
        bool has_body = strcmp(r->method, "POST") == 0 || strcmp(r->method, "PUT") == 0 || strcmp(r->method, "PATCH") == 0;
        if (has_body || r->request_schema) {
            fyxjn_value* rb = fyxjn_new_object();
            fyxjn_value* content = fyxjn_new_object();
            fyxjn_value* media = fyxjn_new_object();
            fyxjn_object_set(media, "schema", json_schema_or(r->request_schema, NULL));
            fyxjn_object_set(content, "application/json", media);
            fyxjn_object_set(rb, "content", content);
            fyxjn_object_set(op, "requestBody", rb);
        }
        fyxjn_value* responses = fyxjn_new_object();
        fyxjn_value* ok = fyxjn_new_object();
        fyxjn_object_set_string(ok, "description", "Success");
        fyxjn_value* content = fyxjn_new_object();
        fyxjn_value* media = fyxjn_new_object();
        fyxjn_object_set(media, "schema", json_schema_or(r->response_schema, NULL));
        fyxjn_object_set(content, "application/json", media);
        fyxjn_object_set(ok, "content", content);
        fyxjn_object_set(responses, "200", ok);
        fyxjn_value* bad = fyxjn_new_object();
        fyxjn_object_set_string(bad, "description", "Error ({\"error\", \"message\", \"status\"})");
        fyxjn_object_set(responses, "default", bad);
        fyxjn_object_set(op, "responses", responses);
        char method[16];
        size_t k = 0;
        const char* m = strcmp(r->method, "*") == 0 ? "get" : r->method;
        for (; m[k] && k + 1 < sizeof(method); k++) method[k] = (char)(m[k] >= 'A' && m[k] <= 'Z' ? m[k] + 32 : m[k]);
        method[k] = '\0';
        fyxjn_object_set(item, method, op);
        if (path) fyxjn_object_set(paths, path, item);
        else fyxjn_free_value(item);
        free(path);
    }
    fyxjn_object_set(doc, "paths", paths);
    char* out = fyxjn_serialize_pretty(doc, 2);
    fyxjn_free_value(doc);
    return out;
}

/* --- Built-in routes --- */

static void route_health(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_app* app = req->app;
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "status", "ok");
    fyxjn_object_set_string(o, "service", app->title);
    fyxjn_object_set_string(o, "version", app->service_version);
    fyxjn_object_set_string(o, "engine", FYXJN_VERSION);
    fyxjn_object_set_number(o, "uptime_s", fyxjn_app_uptime(app));
    fyxjn_res_json(res, 200, o);
}

static void route_ready(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_app* app = req->app;
    double ratio = 0;
    fyxjn_pool_stats ps;
    memset(&ps, 0, sizeof(ps));
    if (app->pool) {
        fyxjn_pool_stats_get(app->pool, &ps);
        ratio = ps.queue_capacity ? (double)ps.queued / ps.queue_capacity : 0;
    }
    bool overloaded = ratio >= app->cfg.ready_queue_ratio || app->eco_level >= 2;
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "status", overloaded ? "overloaded" : "ready");
    fyxjn_object_set_number(o, "queue_ratio", ratio);
    fyxjn_object_set_number(o, "queued", ps.queued);
    fyxjn_object_set_number(o, "active_workers", ps.active);
    fyxjn_object_set_number(o, "eco_level", app->eco_level);
    if (overloaded) fyxjn_res_header(res, "X-FyxJn-Scale-Hint", "scale-out");
    fyxjn_res_json(res, overloaded ? 503 : 200, o);
}

static void route_metrics(fyxjn_request* req, fyxjn_response* res) {
    char* text = fyxjn_metrics_render(req->app->metrics);
    fyxjn_res_text(res, text ? 200 : 500, "text/plain; version=0.0.4; charset=utf-8", text ? text : "");
    free(text);
}

static void route_openapi(fyxjn_request* req, fyxjn_response* res) {
    char* text = fyxjn_app_openapi(req->app);
    if (!text) { fyxjn_res_error(res, 500, "internal", "cannot build the OpenAPI document"); return; }
    fyxjn_res_json_str(res, 200, text);
    free(text);
}

static void route_docs(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_buf b;
    fyxjn_buf_init(&b, 1024);
    fyxjn_buf_puts(&b, "<!doctype html><html><head><meta charset=\"utf-8\"><title>");
    fyxjn_buf_puts(&b, req->app->title);
    fyxjn_buf_puts(&b,
                  " - API docs</title><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                  "<link rel=\"stylesheet\" href=\"https://unpkg.com/swagger-ui-dist@5.17.14/swagger-ui.css\">"
                  "</head><body><div id=\"ui\"></div>"
                  "<script src=\"https://unpkg.com/swagger-ui-dist@5.17.14/swagger-ui-bundle.js\"></script>"
                  "<script>SwaggerUIBundle({url:'/openapi.json',dom_id:'#ui'});</script></body></html>");
    fyxjn_res_text(res, 200, "text/html; charset=utf-8", b.data);
    fyxjn_buf_free(&b);
}

static void builtin_routes(fyxjn_app* app) {
    fyxjn_route_doc doc;
    memset(&doc, 0, sizeof(doc));
    doc.tag = "operations";
    if (app->cfg.enable_health) {
        doc.summary = "Liveness probe";
        fyxjn_app_route_ex(app, "GET", "/health", route_health, NULL, 0, &doc);
        doc.summary = "Readiness probe (503 + X-FyxJn-Scale-Hint when overloaded)";
        fyxjn_app_route_ex(app, "GET", "/ready", route_ready, NULL, 0, &doc);
    }
    if (app->cfg.enable_metrics) {
        doc.summary = "Prometheus metrics";
        fyxjn_app_route_ex(app, "GET", "/metrics", route_metrics, NULL, 0, &doc);
        fyxjn_app_route_ex(app, "GET", "/api/metrics", route_metrics, NULL, 0, &doc);
    }
    if (app->cfg.enable_docs) {
        doc.summary = "OpenAPI 3 document generated from the registered routes";
        fyxjn_app_route_ex(app, "GET", "/openapi.json", route_openapi, NULL, 0, &doc);
        doc.summary = "Interactive API documentation (Swagger UI)";
        fyxjn_app_route_ex(app, "GET", "/docs", route_docs, NULL, 0, &doc);
    }
}
