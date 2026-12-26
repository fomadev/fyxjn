/*
 * FyxJn web framework: Express-style router, middleware, worker-pool
 * execution, HTTPS/TLS, auto-generated OpenAPI documentation, health and
 * readiness probes, Prometheus metrics, Eco-Throttle and a native HTTP
 * client. Networking is powered by Mongoose.
 *
 *   fyxjn_app* app = fyxjn_app_create(NULL);
 *   fyxjn_app_get(app, "/api/user/:id", get_user, NULL);
 *   fyxjn_app_listen(app, &err);
 *   fyxjn_app_run(app);
 */
#ifndef FYXJN_HTTP_H
#define FYXJN_HTTP_H

#include "fyxjn.h"
#include "fyxjn_gate.h"
#include "fyxjn_kv.h"
#include "fyxjn_metrics.h"
#include "fyxjn_pool.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FYXJN_MAX_PARAMS 8
#define FYXJN_MAX_HEADERS 40

typedef struct fyxjn_app fyxjn_app;

typedef struct {
    const char* name;
    const char* value;
} fyxjn_header;

typedef struct fyxjn_request {
    const char* method;
    const char* path;  /* Decoded path, without the query string */
    const char* query; /* Raw query string ("" when absent) */
    const char* body;  /* NUL-terminated copy of the body */
    size_t body_len;
    const char* remote_addr;
    const char* route; /* Matched route pattern ("" when unmatched) */
    int param_count;
    fyxjn_header params[FYXJN_MAX_PARAMS];
    int header_count;
    fyxjn_header headers[FYXJN_MAX_HEADERS];
    void* user;    /* Route user data */
    fyxjn_app* app;
    /* Internal */
    fyxjn_value* json_;
    bool json_parsed_;
    fyxjn_error json_error_;
    char* storage_;
    char params_buf_[512];
    char request_id_[65]; /* X-Request-Id (received or generated) */
    char trace_id_[33];   /* W3C Trace Context trace-id (32 hex digits) */
    char span_id_[17];    /* Span id of this request (16 hex digits) */
} fyxjn_request;

typedef struct fyxjn_response {
    int status;
    char* body; /* Heap buffer owned by the response */
    size_t body_len;
    char content_type[96];
    char headers[1024]; /* Extra headers, "Name: value\r\n" lines */
} fyxjn_response;

typedef void (*fyxjn_handler)(fyxjn_request* req, fyxjn_response* res);
/* Return false to stop the chain (the middleware has filled `res`). */
typedef bool (*fyxjn_middleware)(fyxjn_request* req, fyxjn_response* res, void* user);
typedef void (*fyxjn_timer_fn)(fyxjn_app* app, void* user);

#define FYXJN_ROUTE_ASYNC 1u /* Run the handler on the worker pool */

/* OpenAPI metadata attached to a route (all fields optional). */
typedef struct {
    const char* summary;
    const char* description;
    const char* tag;
    const char* request_schema;  /* JSON Schema as JSON text */
    const char* response_schema; /* JSON Schema as JSON text */
} fyxjn_route_doc;

typedef struct {
    const char* listen_url;     /* Default "http://0.0.0.0:8000" */
    int threads;                /* Worker pool size, 0 = one per CPU, -1 = no pool */
    int queue_capacity;         /* Pending async jobs before 503 (default 1024) */
    size_t max_body_size;       /* Default 16 MiB, 413 above */
    fyxjn_parse_options parse;   /* Limits applied to request JSON */
    const char* tls_cert_file;  /* PEM certificate: enables HTTPS */
    const char* tls_key_file;   /* PEM private key */
    bool cors;                  /* CORS headers and OPTIONS preflight */
    bool access_log;            /* One INFO line per request */
    bool enable_metrics;        /* GET /metrics and /api/metrics */
    bool enable_health;         /* GET /health and /ready */
    bool enable_docs;           /* GET /openapi.json and /docs */
    const char* title;          /* OpenAPI title */
    const char* description;    /* OpenAPI description */
    const char* service_version;
    double ready_queue_ratio;   /* /ready reports 503 above this queue fill ratio (0.9) */
    int heartbeat_ms;           /* Resource sampling period (default 5000, 0 = off) */
    const char* heartbeat_url;  /* Optional URL receiving a POST heartbeat */
    double eco_temp_c;          /* Eco-Throttle: throttle workers above this CPU temperature (0 = off) */
    double eco_load;            /* Eco-Throttle: throttle above this load per CPU (0 = off) */
    double rate_limit_rps;      /* Requests per second per client (X-API-Key or IP), 0 = off */
    int rate_limit_burst;       /* Bucket size (default: 2 x rate_limit_rps, at least 1) */
    int idle_timeout_ms;        /* Close idle keep-alive connections after this delay (default 60000, 0 = off) */
    bool security_headers;      /* nosniff, X-Frame-Options, Referrer-Policy, HSTS over TLS (default on) */
    bool request_id;            /* X-Request-Id and W3C traceparent propagation (default on) */
} fyxjn_app_config;

fyxjn_app_config fyxjn_app_config_default(void);
fyxjn_app*       fyxjn_app_create(const fyxjn_app_config* config);
void            fyxjn_app_destroy(fyxjn_app* app);

bool fyxjn_app_route(fyxjn_app* app, const char* method, const char* pattern, fyxjn_handler h, void* user);
bool fyxjn_app_route_ex(fyxjn_app* app, const char* method, const char* pattern, fyxjn_handler h, void* user,
                       unsigned flags, const fyxjn_route_doc* doc);
#define fyxjn_app_get(app, pattern, h, user)    fyxjn_app_route((app), "GET", (pattern), (h), (user))
#define fyxjn_app_post(app, pattern, h, user)   fyxjn_app_route((app), "POST", (pattern), (h), (user))
#define fyxjn_app_put(app, pattern, h, user)    fyxjn_app_route((app), "PUT", (pattern), (h), (user))
#define fyxjn_app_delete(app, pattern, h, user) fyxjn_app_route((app), "DELETE", (pattern), (h), (user))

void fyxjn_app_use(fyxjn_app* app, fyxjn_middleware mw, void* user);
void fyxjn_app_set_fallback(fyxjn_app* app, fyxjn_handler h, void* user, unsigned flags); /* Unmatched requests */
bool fyxjn_app_add_timer(fyxjn_app* app, unsigned period_ms, fyxjn_timer_fn fn, void* user);

bool fyxjn_app_listen(fyxjn_app* app, fyxjn_error* err);
int  fyxjn_app_port(const fyxjn_app* app); /* Actual port (useful with port 0) */
void fyxjn_app_poll(fyxjn_app* app, int timeout_ms);
int  fyxjn_app_run(fyxjn_app* app);  /* Blocks until fyxjn_app_stop() */
void fyxjn_app_stop(fyxjn_app* app); /* Thread-safe and signal-safe */

fyxjn_metrics*          fyxjn_app_metrics(fyxjn_app* app);
fyxjn_kv*               fyxjn_app_kv(fyxjn_app* app);
fyxjn_pool*             fyxjn_app_pool(fyxjn_app* app);
const fyxjn_app_config* fyxjn_app_config_get(const fyxjn_app* app);
double                 fyxjn_app_uptime(const fyxjn_app* app); /* Seconds */
int                    fyxjn_app_eco_level(const fyxjn_app* app); /* 0 = normal, 1 = throttled, 2 = critical */
char*                  fyxjn_app_openapi(fyxjn_app* app);       /* OpenAPI 3.0 document, caller frees */

/* Safe-Gate reverse proxy: unmatched requests are sanitized, then forwarded. */
bool fyxjn_app_enable_gate_proxy(fyxjn_app* app, const char* upstream_url, const fyxjn_gate_policy* policy);

/* Plugins (.so / .dll), see fyxjn_plugin.h. */
bool fyxjn_app_load_plugin(fyxjn_app* app, const char* path, fyxjn_error* err);

/* --- Request helpers --- */

const char* fyxjn_req_param(const fyxjn_request* req, const char* name);
const char* fyxjn_req_header(const fyxjn_request* req, const char* name);
bool        fyxjn_req_query(const fyxjn_request* req, const char* name, char* out, size_t out_size);
fyxjn_value* fyxjn_req_json(fyxjn_request* req); /* Lazily parsed, owned by the request */
const fyxjn_error* fyxjn_req_json_error(const fyxjn_request* req);
const char* fyxjn_req_id(const fyxjn_request* req);       /* "" when request IDs are disabled */
const char* fyxjn_req_trace_id(const fyxjn_request* req); /* 32 hex digits, "" when disabled */
/* traceparent value for an outgoing call made on behalf of this request:
 * same trace id, this request's span as parent. Returns false when disabled. */
bool        fyxjn_req_traceparent(const fyxjn_request* req, char* out, size_t out_size);

/* --- Response helpers --- */

void fyxjn_res_status(fyxjn_response* res, int status);
void fyxjn_res_header(fyxjn_response* res, const char* name, const char* value);
void fyxjn_res_json(fyxjn_response* res, int status, fyxjn_value* body); /* Takes ownership */
void fyxjn_res_json_str(fyxjn_response* res, int status, const char* json);
void fyxjn_res_text(fyxjn_response* res, int status, const char* content_type, const char* text);
void fyxjn_res_bytes(fyxjn_response* res, int status, const char* content_type, const void* data, size_t len);
void fyxjn_res_error(fyxjn_response* res, int status, const char* code, const char* message);

/* Route pattern matching ("/api/user/:id", "/static/ *"), exposed for tests. */
bool fyxjn_route_match(const char* pattern, const char* path, fyxjn_request* req);

/* --- HTTP client --- */

typedef struct {
    const char* method;       /* Default "GET" (or "POST" when a body is given) */
    const char* url;          /* http:// or https:// */
    const char* headers;      /* Extra raw headers, "Name: value\r\n" lines */
    const void* body;
    size_t body_len;
    const char* content_type; /* Default "application/json" when a body is given */
    int timeout_ms;           /* Default 10000 */
    const char* ca_file;      /* PEM CA bundle: enables certificate verification */
} fyxjn_http_options;

typedef struct {
    int status;
    char* headers; /* Raw response headers */
    char* body;
    size_t body_len;
} fyxjn_http_response;

bool        fyxjn_http_request(const fyxjn_http_options* opts, fyxjn_http_response* resp, fyxjn_error* err);
bool        fyxjn_http_get(const char* url, int timeout_ms, fyxjn_http_response* resp, fyxjn_error* err);
bool        fyxjn_http_post_json(const char* url, const fyxjn_value* body, int timeout_ms, fyxjn_http_response* resp,
                                fyxjn_error* err);
fyxjn_value* fyxjn_http_response_json(const fyxjn_http_response* resp, fyxjn_error* err);
bool        fyxjn_http_response_header(const fyxjn_http_response* resp, const char* name, char* out, size_t out_size);
void        fyxjn_http_response_free(fyxjn_http_response* resp);

#ifdef __cplusplus
}
#endif

#endif
