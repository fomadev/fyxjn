#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "app_internal.h"
#include "../../include/fyxjn_log.h"
#include "../common/buf.h"
#include "../core/internal.h"

#include <stdio.h>
#include <string.h>

/*
 * FyxJn Safe-Gate: a JSON firewall placed in front of slower or more fragile
 * back-ends (Node.js, Python, ...). Every unmatched request is checked by the
 * Guardian sanitizer; malicious or malformed payloads are rejected before
 * they ever reach the upstream service, clean ones are forwarded.
 */

typedef struct {
    char* upstream;
    fyxjn_gate_policy policy;
} proxy_state;

static const char* forwarded_headers[] = {"Authorization", "Accept", "Accept-Language", "User-Agent", "Cookie",
                                          "X-Request-Id", "X-Correlation-Id"};

static int status_for(const char* reason) {
    if (strcmp(reason, "size_limit") == 0) return 413;
    if (strcmp(reason, "malformed") == 0 || strcmp(reason, "empty_or_truncated") == 0) return 400;
    return 422;
}

static void proxy_handler(fyxjn_request* req, fyxjn_response* res) {
    proxy_state* st = req->user;
    fyxjn_app* app = req->app;
    if (req->body_len > 0) {
        fyxjn_gate_verdict v;
        if (!fyxjn_gate_check(req->body, req->body_len, &st->policy, &v)) {
            char labels[96];
            snprintf(labels, sizeof(labels), "reason=\"%s\"", v.reason);
            fyxjn_metric_inc(fyxjn_metrics_counter(app->metrics, "fyxjn_gate_blocked_total", "Requests blocked by Safe-Gate", labels));
            FYXJN_WARN("gate", "blocked %s %s from %s: %s", req->method, req->path, req->remote_addr, v.error.message);
            fyxjn_res_error(res, status_for(v.reason), v.reason, v.error.message);
            return;
        }
    }
    fyxjn_buf url;
    fyxjn_buf_init(&url, 256);
    fyxjn_buf_puts(&url, st->upstream);
    fyxjn_buf_puts(&url, req->path);
    if (req->query && *req->query) {
        fyxjn_buf_putc(&url, '?');
        fyxjn_buf_puts(&url, req->query);
    }
    fyxjn_buf headers;
    fyxjn_buf_init(&headers, 256);
    for (size_t i = 0; i < sizeof(forwarded_headers) / sizeof(forwarded_headers[0]); i++) {
        const char* v = fyxjn_req_header(req, forwarded_headers[i]);
        if (v) fyxjn_buf_printf(&headers, "%s: %s\r\n", forwarded_headers[i], v);
    }
    fyxjn_buf_printf(&headers, "X-Forwarded-For: %s\r\nX-FyxJn-Gate: passed\r\n", req->remote_addr);

    fyxjn_http_options o;
    memset(&o, 0, sizeof(o));
    o.method = req->method;
    o.url = url.data;
    o.headers = headers.data;
    o.body = req->body;
    o.body_len = req->body_len;
    o.content_type = fyxjn_req_header(req, "Content-Type");
    o.timeout_ms = 30000;
    fyxjn_http_response up;
    fyxjn_error err;
    if (url.data && fyxjn_http_request(&o, &up, &err)) {
        char ct[96] = "application/octet-stream";
        fyxjn_http_response_header(&up, "Content-Type", ct, sizeof(ct));
        fyxjn_res_bytes(res, up.status, ct, up.body, up.body_len);
        fyxjn_res_header(res, "X-FyxJn-Gate", "passed");
        fyxjn_metric_inc(fyxjn_metrics_counter(app->metrics, "fyxjn_gate_forwarded_total", "Requests forwarded upstream by Safe-Gate", NULL));
        fyxjn_http_response_free(&up);
    } else {
        fyxjn_metric_inc(fyxjn_metrics_counter(app->metrics, "fyxjn_gate_upstream_errors_total", "Upstream failures seen by Safe-Gate", NULL));
        fyxjn_res_error(res, err.code == FYXJN_ERR_TIMEOUT ? 504 : 502, "bad_gateway", err.message);
    }
    fyxjn_buf_free(&url);
    fyxjn_buf_free(&headers);
}

bool fyxjn_app_enable_gate_proxy(fyxjn_app* app, const char* upstream_url, const fyxjn_gate_policy* policy) {
    if (!app || !upstream_url) return false;
    proxy_state* st = calloc(1, sizeof(*st));
    if (!st) return false;
    st->upstream = fyxjn_strdup(upstream_url);
    if (!st->upstream) { free(st); return false; }
    size_t n = strlen(st->upstream);
    while (n > 0 && st->upstream[n - 1] == '/') st->upstream[--n] = '\0';
    st->policy = policy ? *policy : fyxjn_gate_policy_default();
    if (app->proxy) fyxjn_proxy_free_internal(app->proxy);
    app->proxy = st;
    fyxjn_app_set_fallback(app, proxy_handler, st, FYXJN_ROUTE_ASYNC);
    FYXJN_INFO("gate", "Safe-Gate enabled: unmatched requests are sanitized and forwarded to %s", st->upstream);
    return true;
}

void fyxjn_proxy_free_internal(void* proxy) {
    proxy_state* st = proxy;
    if (!st) return;
    free(st->upstream);
    free(st);
}
