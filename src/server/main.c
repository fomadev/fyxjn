/*
 * fyxjn-server: the FyxJn micro-service.
 *
 * Exposes the whole engine over HTTP(S): echo/format, schema validation,
 * JSONPath queries, repair, diff/patch, MessagePack, the embedded key-value
 * store, metrics, health probes, OpenAPI docs, Safe-Gate proxy, plugins and
 * gossip clustering. Run `fyxjn-server --help` for the options.
 */
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "../../include/fyxjn.h"
#include "../../include/fyxjn_cluster.h"
#include "../../include/fyxjn_http.h"
#include "../../include/fyxjn_log.h"
#include "../../include/fyxjn_msgpack.h"
#include "../../include/fyxjn_patch.h"
#include "../../include/fyxjn_query.h"
#include "../../include/fyxjn_repair.h"
#include "../../include/fyxjn_schema.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PLUGINS 16
#define MAX_SEEDS 16

typedef struct {
    fyxjn_app_config app;
    const char* plugins[MAX_PLUGINS];
    int nplugins;
    const char* gate_upstream;
    const char* cluster_bind;
    const char* cluster_advertise;
    const char* cluster_name;
    const char* seeds[MAX_SEEDS];
    int nseeds;
    const char* kv_snapshot;
    const char* kv_wal;
    bool kv_wal_sync;
    fyxjn_value* config_doc; /* Keeps strings from --config alive */
} server_options;

static fyxjn_app* g_app = NULL;
static fyxjn_cluster* g_cluster = NULL;

static void on_signal(int sig) {
    (void)sig;
    fyxjn_app_stop(g_app);
}

/* --- Helpers --- */

static fyxjn_value* body_object(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* doc = fyxjn_req_json(req);
    if (!doc) {
        fyxjn_res_error(res, 400, "invalid_json", fyxjn_req_json_error(req)->message);
        return NULL;
    }
    if (doc->type != FYXJN_OBJECT) {
        fyxjn_res_error(res, 400, "invalid_request", "request body must be a JSON object");
        return NULL;
    }
    return doc;
}

static const fyxjn_value* require_member(const fyxjn_value* obj, const char* key, fyxjn_response* res) {
    const fyxjn_value* v = fyxjn_get_member(obj, key);
    if (!v) {
        char msg[96];
        snprintf(msg, sizeof(msg), "missing '%s' member", key);
        fyxjn_res_error(res, 400, "invalid_request", msg);
    }
    return v;
}

static int query_int(fyxjn_request* req, const char* name, int fallback) {
    char buf[32];
    if (!fyxjn_req_query(req, name, buf, sizeof(buf)) || !*buf) return fallback;
    return atoi(buf);
}

/* --- JSON tools --- */

static void h_data(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* doc = fyxjn_req_json(req);
    if (!doc) {
        fyxjn_res_error(res, 400, "invalid_json", fyxjn_req_json_error(req)->message);
        return;
    }
    fyxjn_res_json(res, 200, fyxjn_clone(doc));
}

static void h_format(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* doc = fyxjn_req_json(req);
    if (!doc) { fyxjn_res_error(res, 400, "invalid_json", fyxjn_req_json_error(req)->message); return; }
    fyxjn_serialize_options o = {query_int(req, "indent", 2), query_int(req, "sort", 0) != 0, false};
    size_t n;
    char* text = fyxjn_serialize_ex(doc, &o, &n);
    fyxjn_res_bytes(res, 200, "application/json", text, n);
    free(text);
}

static void h_validate(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* body = body_object(req, res);
    if (!body) return;
    const fyxjn_value* schema = require_member(body, "schema", res);
    const fyxjn_value* data = schema ? require_member(body, "data", res) : NULL;
    if (!data) return;
    fyxjn_schema_report rep;
    bool ok = fyxjn_schema_validate(schema, data, &rep);
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_bool(o, "valid", ok);
    fyxjn_object_set_number(o, "error_count", rep.total);
    fyxjn_object_set(o, "errors", fyxjn_schema_report_to_value(&rep));
    fyxjn_res_json(res, ok ? 200 : 422, o);
}

static void h_query(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* body = body_object(req, res);
    if (!body) return;
    const char* q = fyxjn_get_string(body, "query");
    const fyxjn_value* data = fyxjn_get_member(body, "data");
    if (!q || !data) { fyxjn_res_error(res, 400, "invalid_request", "expected {\"query\": \"$...\", \"data\": ...}"); return; }
    fyxjn_error err;
    fyxjn_value* matches = fyxjn_query(data, q, &err);
    if (!matches) { fyxjn_res_error(res, 400, "invalid_query", err.message); return; }
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_number(o, "count", matches->as.array.count);
    fyxjn_object_set(o, "matches", matches);
    fyxjn_res_json(res, 200, o);
}

static void h_repair(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_repair_report rep;
    size_t n;
    char* fixed = fyxjn_repair(req->body, req->body_len, &n, &rep);
    if (!fixed) { fyxjn_res_error(res, 422, "unrepairable", "no JSON value could be recovered"); return; }
    fyxjn_result r = fyxjn_parse_n(fixed, n);
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_bool(o, "valid", r.is_valid);
    fyxjn_object_set_string(o, "repaired", fixed);
    fyxjn_object_set(o, "report", fyxjn_repair_report_to_value(&rep));
    if (r.is_valid) fyxjn_object_set(o, "result", r.root);
    fyxjn_res_json(res, 200, o);
    free(fixed);
}

static void h_diff(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* body = body_object(req, res);
    if (!body) return;
    const fyxjn_value* from = require_member(body, "from", res);
    const fyxjn_value* to = from ? require_member(body, "to", res) : NULL;
    if (!to) return;
    char mode[16] = "";
    fyxjn_req_query(req, "mode", mode, sizeof(mode));
    fyxjn_res_json(res, 200, strcmp(mode, "merge") == 0 ? fyxjn_merge_diff(from, to) : fyxjn_diff(from, to));
}

static void h_patch(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* body = body_object(req, res);
    if (!body) return;
    const fyxjn_value* doc = require_member(body, "document", res);
    const fyxjn_value* patch = doc ? require_member(body, "patch", res) : NULL;
    if (!patch) return;
    fyxjn_value* out = fyxjn_clone(doc);
    fyxjn_error err;
    if (patch->type == FYXJN_OBJECT) { /* Merge patch (RFC 7396) */
        fyxjn_res_json(res, 200, fyxjn_merge_patch(out, patch));
        return;
    }
    if (!fyxjn_patch_apply(&out, patch, &err)) {
        fyxjn_free_value(out);
        fyxjn_res_error(res, err.code == FYXJN_ERR_TEST_FAILED ? 409 : 422, fyxjn_error_name(err.code), err.message);
        return;
    }
    fyxjn_res_json(res, 200, out);
}

static void h_msgpack_encode(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* doc = fyxjn_req_json(req);
    if (!doc) { fyxjn_res_error(res, 400, "invalid_json", fyxjn_req_json_error(req)->message); return; }
    size_t n;
    uint8_t* bin = fyxjn_msgpack_encode(doc, &n);
    char ratio[32];
    snprintf(ratio, sizeof(ratio), "%.3f", req->body_len ? (double)n / (double)req->body_len : 0.0);
    fyxjn_res_bytes(res, 200, "application/msgpack", bin, n);
    fyxjn_res_header(res, "X-FyxJn-Size-Ratio", ratio);
    free(bin);
}

static void h_msgpack_decode(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_error err;
    fyxjn_value* v = fyxjn_msgpack_decode((const uint8_t*)req->body, req->body_len, &err);
    if (!v) { fyxjn_res_error(res, 400, "invalid_msgpack", err.message); return; }
    fyxjn_res_json(res, 200, v);
}

/* --- Key-value store --- */

static void h_kv_list(fyxjn_request* req, fyxjn_response* res) {
    char prefix[128] = "";
    fyxjn_req_query(req, "prefix", prefix, sizeof(prefix));
    fyxjn_value* keys = fyxjn_kv_keys(fyxjn_app_kv(req->app), prefix);
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_number(o, "count", keys ? keys->as.array.count : 0);
    fyxjn_object_set(o, "keys", keys);
    fyxjn_res_json(res, 200, o);
}

static void h_kv_get(fyxjn_request* req, fyxjn_response* res) {
    const char* key = fyxjn_req_param(req, "key");
    fyxjn_value* v = fyxjn_kv_get(fyxjn_app_kv(req->app), key);
    if (!v) { fyxjn_res_error(res, 404, "not_found", "no such key"); return; }
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "key", key);
    fyxjn_object_set(o, "value", v);
    fyxjn_object_set_number(o, "ttl_ms", (double)fyxjn_kv_ttl(fyxjn_app_kv(req->app), key));
    fyxjn_res_json(res, 200, o);
}

static void h_kv_put(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* v = fyxjn_req_json(req);
    if (!v) { fyxjn_res_error(res, 400, "invalid_json", fyxjn_req_json_error(req)->message); return; }
    int ttl = query_int(req, "ttl", 0);
    const char* key = fyxjn_req_param(req, "key");
    if (!fyxjn_kv_set(fyxjn_app_kv(req->app), key, v, ttl > 0 ? (uint64_t)ttl : 0)) {
        fyxjn_res_error(res, 500, "store_error", "cannot store the value");
        return;
    }
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "key", key);
    fyxjn_object_set_bool(o, "stored", true);
    fyxjn_res_json(res, 201, o);
}

static void h_kv_delete(fyxjn_request* req, fyxjn_response* res) {
    bool deleted = fyxjn_kv_del(fyxjn_app_kv(req->app), fyxjn_req_param(req, "key"));
    if (!deleted) { fyxjn_res_error(res, 404, "not_found", "no such key"); return; }
    res->status = 204;
}

static void h_kv_incr(fyxjn_request* req, fyxjn_response* res) {
    char by[32] = "1";
    fyxjn_req_query(req, "by", by, sizeof(by));
    double result;
    const char* key = fyxjn_req_param(req, "key");
    if (!fyxjn_kv_incr(fyxjn_app_kv(req->app), key, atof(by), &result)) {
        fyxjn_res_error(res, 409, "type_mismatch", "the stored value is not a number");
        return;
    }
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "key", key);
    fyxjn_object_set_number(o, "value", result);
    fyxjn_res_json(res, 200, o);
}

/* --- Information --- */

static void h_info(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "engine", "FyxJn");
    fyxjn_object_set_string(o, "version", fyxjn_version());
    fyxjn_object_set_string(o, "simd", fyxjn_simd_backend());
    fyxjn_object_set_string(o, "features", fyxjn_build_features());
    fyxjn_object_set_number(o, "uptime_s", fyxjn_app_uptime(req->app));
    fyxjn_pool* p = fyxjn_app_pool(req->app);
    if (p) {
        fyxjn_pool_stats ps;
        fyxjn_pool_stats_get(p, &ps);
        fyxjn_object_set_number(o, "worker_threads", ps.threads);
    }
    fyxjn_object_set_number(o, "eco_level", fyxjn_app_eco_level(req->app));
    if (g_cluster) fyxjn_object_set_string(o, "node_id", fyxjn_cluster_node_id(g_cluster));
    fyxjn_res_json(res, 200, o);
}

static void h_cluster(fyxjn_request* req, fyxjn_response* res) {
    (void)req;
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "node_id", fyxjn_cluster_node_id(g_cluster));
    fyxjn_object_set_number(o, "alive", fyxjn_cluster_alive_count(g_cluster));
    char best[128];
    if (fyxjn_cluster_least_loaded(g_cluster, best, sizeof(best))) fyxjn_object_set_string(o, "least_loaded_peer", best);
    fyxjn_object_set(o, "members", fyxjn_cluster_members(g_cluster));
    fyxjn_res_json(res, 200, o);
}

static void register_routes(fyxjn_app* app) {
    fyxjn_route_doc d;
    memset(&d, 0, sizeof(d));
#define ROUTE(m, p, h, fl, tag_, sum, rq, rs)                         \
    do {                                                               \
        d.tag = tag_; d.summary = sum; d.request_schema = rq; d.response_schema = rs; \
        fyxjn_app_route_ex(app, m, p, h, NULL, fl, &d);                 \
    } while (0)
    const unsigned A = FYXJN_ROUTE_ASYNC;
    ROUTE("POST", "/api/data", h_data, A, "json", "Parse and echo a JSON document (1.x compatible)", NULL, NULL);
    ROUTE("POST", "/api/format", h_format, A, "json", "Pretty-print (?indent=N&sort=1)", NULL, NULL);
    ROUTE("POST", "/api/validate", h_validate, A, "json", "Validate data against a JSON Schema",
          "{\"type\":\"object\",\"required\":[\"schema\",\"data\"],\"properties\":{\"schema\":{\"type\":\"object\"},\"data\":{}}}",
          "{\"type\":\"object\",\"properties\":{\"valid\":{\"type\":\"boolean\"},\"errors\":{\"type\":\"array\"}}}");
    ROUTE("POST", "/api/query", h_query, A, "json", "Run a JSONPath (FyxQuery) expression",
          "{\"type\":\"object\",\"required\":[\"query\",\"data\"],\"properties\":{\"query\":{\"type\":\"string\"},\"data\":{}}}",
          "{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"integer\"},\"matches\":{\"type\":\"array\"}}}");
    ROUTE("POST", "/api/repair", h_repair, A, "json", "Repair almost-JSON text (fuzzy parsing)", NULL, NULL);
    ROUTE("POST", "/api/diff", h_diff, A, "json", "JSON Patch between two documents (?mode=merge for RFC 7396)",
          "{\"type\":\"object\",\"required\":[\"from\",\"to\"]}", NULL);
    ROUTE("POST", "/api/patch", h_patch, A, "json", "Apply a JSON Patch (array) or a Merge Patch (object)",
          "{\"type\":\"object\",\"required\":[\"document\",\"patch\"]}", NULL);
    ROUTE("POST", "/api/msgpack/encode", h_msgpack_encode, A, "binary", "Convert JSON to MessagePack", NULL, NULL);
    ROUTE("POST", "/api/msgpack/decode", h_msgpack_decode, A, "binary", "Convert MessagePack to JSON", NULL, NULL);
    ROUTE("GET", "/api/kv", h_kv_list, 0, "store", "List keys (?prefix=)", NULL, NULL);
    ROUTE("GET", "/api/kv/:key", h_kv_get, 0, "store", "Read a key", NULL, NULL);
    ROUTE("PUT", "/api/kv/:key", h_kv_put, 0, "store", "Store a JSON value (?ttl=ms)", NULL, NULL);
    ROUTE("DELETE", "/api/kv/:key", h_kv_delete, 0, "store", "Delete a key", NULL, NULL);
    ROUTE("POST", "/api/kv/:key/incr", h_kv_incr, 0, "store", "Atomically increment a number (?by=N)", NULL, NULL);
    ROUTE("GET", "/api/info", h_info, 0, "operations", "Engine version, SIMD backend and features", NULL, NULL);
#undef ROUTE
}

/* --- Command line --- */

static void usage(void) {
    printf("FyxJn server %s\n\n"
           "Usage: fyxjn-server [options]\n\n"
           "  --listen URL           Listen address (default http://0.0.0.0:8000)\n"
           "  --port N               Shortcut for --listen http://0.0.0.0:N\n"
           "  --threads N            Worker threads (0 = one per CPU, -1 = none)\n"
           "  --queue N              Pending async jobs before 503 (default 1024)\n"
           "  --max-body BYTES       Largest accepted body (default 16777216)\n"
           "  --max-depth N          JSON nesting limit (default 512)\n"
           "  --tls-cert FILE        PEM certificate (enables HTTPS)\n"
           "  --tls-key FILE         PEM private key\n"
           "  --log-level LEVEL      trace|debug|info|warn|error|off (default info)\n"
           "  --log-json             Structured JSON logs\n"
           "  --no-access-log        Disable per-request logging\n"
           "  --no-cors              Disable CORS headers\n"
           "  --rate-limit RPS       Requests per second per client (X-API-Key or IP), 0 = off\n"
           "  --rate-burst N         Rate-limit bucket size (default 2 x RPS)\n"
           "  --idle-timeout MS      Close idle keep-alive connections (default 60000, 0 = off)\n"
           "  --no-security-headers  Do not send nosniff / X-Frame-Options / Referrer-Policy\n"
           "  --no-request-id        Disable X-Request-Id and traceparent propagation\n"
           "  --plugin FILE          Load a plugin (.so/.dll), repeatable\n"
           "  --gate-upstream URL    Safe-Gate: sanitize and forward unmatched requests\n"
           "  --kv-snapshot FILE     Load the key-value store at start, save it on exit\n"
           "  --kv-wal FILE          Write-ahead log of every KV change, replayed at start\n"
           "  --kv-wal-sync          fsync the WAL after each change (power-loss safe)\n"
           "  --heartbeat-ms N       Resource sampling period (default 5000)\n"
           "  --heartbeat-url URL    POST a heartbeat to this URL\n"
           "  --eco-temp C           Eco-Throttle above this CPU temperature\n"
           "  --eco-load L           Eco-Throttle above this load per CPU\n"
           "  --cluster-bind URL     Enable gossip clustering, e.g. udp://0.0.0.0:7946\n"
           "  --cluster-advertise U  Gossip address announced to peers\n"
           "  --cluster-name NAME    Node name\n"
           "  --seed URL             Gossip seed, repeatable\n"
           "  --config FILE          JSON configuration file (keys mirror the options)\n"
           "  --version, --help\n",
           FYXJN_VERSION);
}

static const char* cfg_str(const fyxjn_value* cfg, const char* key, const char* fallback) {
    const char* s = fyxjn_get_string(cfg, key);
    return s ? s : fallback;
}

static bool load_config(const char* path, server_options* o) {
    fyxjn_error err;
    fyxjn_parse_options po = fyxjn_parse_options_default();
    po.flags = FYXJN_PARSE_RELAXED; /* Comments and trailing commas are welcome in config files */
    fyxjn_value* cfg = fyxjn_parse_file(path, &po, &err);
    if (!cfg) { fprintf(stderr, "config: %s\n", err.message); return false; }
    o->config_doc = cfg;
    fyxjn_app_config* a = &o->app;
    a->listen_url = cfg_str(cfg, "listen", a->listen_url);
    if (fyxjn_get_member(cfg, "threads")) a->threads = (int)fyxjn_get_int(cfg, "threads");
    if (fyxjn_get_member(cfg, "queue")) a->queue_capacity = (int)fyxjn_get_int(cfg, "queue");
    if (fyxjn_get_member(cfg, "max_body")) a->max_body_size = (size_t)fyxjn_get_int(cfg, "max_body");
    if (fyxjn_get_member(cfg, "max_depth")) a->parse.max_depth = (int)fyxjn_get_int(cfg, "max_depth");
    a->tls_cert_file = cfg_str(cfg, "tls_cert", a->tls_cert_file);
    a->tls_key_file = cfg_str(cfg, "tls_key", a->tls_key_file);
    a->title = cfg_str(cfg, "title", a->title);
    a->heartbeat_url = cfg_str(cfg, "heartbeat_url", a->heartbeat_url);
    if (fyxjn_get_member(cfg, "heartbeat_ms")) a->heartbeat_ms = (int)fyxjn_get_int(cfg, "heartbeat_ms");
    if (fyxjn_get_member(cfg, "eco_temp")) a->eco_temp_c = fyxjn_get_number(cfg, "eco_temp");
    if (fyxjn_get_member(cfg, "eco_load")) a->eco_load = fyxjn_get_number(cfg, "eco_load");
    if (fyxjn_get_member(cfg, "cors")) a->cors = fyxjn_get_bool(cfg, "cors");
    if (fyxjn_get_member(cfg, "rate_limit")) a->rate_limit_rps = fyxjn_get_number(cfg, "rate_limit");
    if (fyxjn_get_member(cfg, "rate_burst")) a->rate_limit_burst = (int)fyxjn_get_int(cfg, "rate_burst");
    if (fyxjn_get_member(cfg, "idle_timeout_ms")) a->idle_timeout_ms = (int)fyxjn_get_int(cfg, "idle_timeout_ms");
    if (fyxjn_get_member(cfg, "security_headers")) a->security_headers = fyxjn_get_bool(cfg, "security_headers");
    if (fyxjn_get_member(cfg, "request_id")) a->request_id = fyxjn_get_bool(cfg, "request_id");
    if (fyxjn_get_member(cfg, "access_log")) a->access_log = fyxjn_get_bool(cfg, "access_log");
    const char* level = fyxjn_get_string(cfg, "log_level");
    fyxjn_log_level lv;
    if (level && fyxjn_log_level_parse(level, &lv)) fyxjn_log_set_level(lv);
    if (fyxjn_get_bool(cfg, "log_json")) fyxjn_log_set_json(true);
    o->gate_upstream = cfg_str(cfg, "gate_upstream", o->gate_upstream);
    o->kv_snapshot = cfg_str(cfg, "kv_snapshot", o->kv_snapshot);
    o->kv_wal = cfg_str(cfg, "kv_wal", o->kv_wal);
    if (fyxjn_get_member(cfg, "kv_wal_sync")) o->kv_wal_sync = fyxjn_get_bool(cfg, "kv_wal_sync");
    o->cluster_bind = cfg_str(cfg, "cluster_bind", o->cluster_bind);
    o->cluster_advertise = cfg_str(cfg, "cluster_advertise", o->cluster_advertise);
    o->cluster_name = cfg_str(cfg, "cluster_name", o->cluster_name);
    const fyxjn_value* plugins = fyxjn_get_member(cfg, "plugins");
    for (int i = 0; plugins && plugins->type == FYXJN_ARRAY && i < plugins->as.array.count && o->nplugins < MAX_PLUGINS; i++)
        if (plugins->as.array.items[i]->type == FYXJN_STRING) o->plugins[o->nplugins++] = plugins->as.array.items[i]->as.string;
    const fyxjn_value* seeds = fyxjn_get_member(cfg, "seeds");
    for (int i = 0; seeds && seeds->type == FYXJN_ARRAY && i < seeds->as.array.count && o->nseeds < MAX_SEEDS; i++)
        if (seeds->as.array.items[i]->type == FYXJN_STRING) o->seeds[o->nseeds++] = seeds->as.array.items[i]->as.string;
    return true;
}

static int parse_args(int argc, char** argv, server_options* o, char* listen_buf, size_t listen_n) {
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : NULL;
#define NEED_VALUE() do { if (!v) { fprintf(stderr, "%s requires a value\n", a); return 2; } i++; } while (0)
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 1; }
        else if (!strcmp(a, "--version") || !strcmp(a, "-v")) { printf("fyxjn-server %s\n", FYXJN_VERSION); return 1; }
        else if (!strcmp(a, "--config")) { NEED_VALUE(); if (!load_config(v, o)) return 2; }
        else if (!strcmp(a, "--listen")) { NEED_VALUE(); o->app.listen_url = v; }
        else if (!strcmp(a, "--port")) { NEED_VALUE(); snprintf(listen_buf, listen_n, "http://0.0.0.0:%s", v); o->app.listen_url = listen_buf; }
        else if (!strcmp(a, "--threads")) { NEED_VALUE(); o->app.threads = atoi(v); }
        else if (!strcmp(a, "--queue")) { NEED_VALUE(); o->app.queue_capacity = atoi(v); }
        else if (!strcmp(a, "--max-body")) { NEED_VALUE(); o->app.max_body_size = (size_t)strtoull(v, NULL, 10); }
        else if (!strcmp(a, "--max-depth")) { NEED_VALUE(); o->app.parse.max_depth = atoi(v); }
        else if (!strcmp(a, "--tls-cert")) { NEED_VALUE(); o->app.tls_cert_file = v; }
        else if (!strcmp(a, "--tls-key")) { NEED_VALUE(); o->app.tls_key_file = v; }
        else if (!strcmp(a, "--log-level")) {
            NEED_VALUE();
            fyxjn_log_level lv;
            if (!fyxjn_log_level_parse(v, &lv)) { fprintf(stderr, "unknown log level '%s'\n", v); return 2; }
            fyxjn_log_set_level(lv);
        }
        else if (!strcmp(a, "--log-json")) fyxjn_log_set_json(true);
        else if (!strcmp(a, "--no-access-log")) o->app.access_log = false;
        else if (!strcmp(a, "--no-cors")) o->app.cors = false;
        else if (!strcmp(a, "--rate-limit")) { NEED_VALUE(); o->app.rate_limit_rps = atof(v); }
        else if (!strcmp(a, "--rate-burst")) { NEED_VALUE(); o->app.rate_limit_burst = atoi(v); }
        else if (!strcmp(a, "--idle-timeout")) { NEED_VALUE(); o->app.idle_timeout_ms = atoi(v); }
        else if (!strcmp(a, "--no-security-headers")) o->app.security_headers = false;
        else if (!strcmp(a, "--no-request-id")) o->app.request_id = false;
        else if (!strcmp(a, "--kv-wal")) { NEED_VALUE(); o->kv_wal = v; }
        else if (!strcmp(a, "--kv-wal-sync")) o->kv_wal_sync = true;
        else if (!strcmp(a, "--plugin")) { NEED_VALUE(); if (o->nplugins < MAX_PLUGINS) o->plugins[o->nplugins++] = v; }
        else if (!strcmp(a, "--gate-upstream")) { NEED_VALUE(); o->gate_upstream = v; }
        else if (!strcmp(a, "--kv-snapshot")) { NEED_VALUE(); o->kv_snapshot = v; }
        else if (!strcmp(a, "--heartbeat-ms")) { NEED_VALUE(); o->app.heartbeat_ms = atoi(v); }
        else if (!strcmp(a, "--heartbeat-url")) { NEED_VALUE(); o->app.heartbeat_url = v; }
        else if (!strcmp(a, "--eco-temp")) { NEED_VALUE(); o->app.eco_temp_c = atof(v); }
        else if (!strcmp(a, "--eco-load")) { NEED_VALUE(); o->app.eco_load = atof(v); }
        else if (!strcmp(a, "--cluster-bind")) { NEED_VALUE(); o->cluster_bind = v; }
        else if (!strcmp(a, "--cluster-advertise")) { NEED_VALUE(); o->cluster_advertise = v; }
        else if (!strcmp(a, "--cluster-name")) { NEED_VALUE(); o->cluster_name = v; }
        else if (!strcmp(a, "--seed")) { NEED_VALUE(); if (o->nseeds < MAX_SEEDS) o->seeds[o->nseeds++] = v; }
        else { fprintf(stderr, "unknown option '%s' (see --help)\n", a); return 2; }
#undef NEED_VALUE
    }
    return 0;
}

int main(int argc, char** argv) {
    server_options o;
    memset(&o, 0, sizeof(o));
    o.app = fyxjn_app_config_default();
    o.app.title = "FyxJn Server";
    char listen_buf[96];
    int rc = parse_args(argc, argv, &o, listen_buf, sizeof(listen_buf));
    if (rc) {
        fyxjn_free_value(o.config_doc);
        return rc == 1 ? 0 : rc;
    }

    printf("FyxJn Micro-service v%s (SIMD: %s)\n", FYXJN_VERSION, fyxjn_simd_backend());
    g_app = fyxjn_app_create(&o.app);
    if (!g_app) { fprintf(stderr, "cannot create the application\n"); return 1; }
    register_routes(g_app);

    fyxjn_error err;
    for (int i = 0; i < o.nplugins; i++)
        if (!fyxjn_app_load_plugin(g_app, o.plugins[i], &err)) FYXJN_ERROR("server", "%s", err.message);
    if (o.gate_upstream) fyxjn_app_enable_gate_proxy(g_app, o.gate_upstream, NULL);
    if (o.kv_snapshot && !fyxjn_kv_load(fyxjn_app_kv(g_app), o.kv_snapshot, &err))
        FYXJN_INFO("server", "no snapshot loaded (%s)", err.message);
    if (o.kv_wal) { /* After the snapshot: the log holds the changes made since */
        if (fyxjn_kv_wal_open(fyxjn_app_kv(g_app), o.kv_wal, o.kv_wal_sync, &err))
            FYXJN_INFO("server", "KV write-ahead log %s (%lu record(s) replayed)", o.kv_wal,
                      (unsigned long)fyxjn_kv_wal_replayed(fyxjn_app_kv(g_app)));
        else
            FYXJN_ERROR("server", "%s", err.message);
    }

    if (!fyxjn_app_listen(g_app, &err)) {
        FYXJN_FATAL("server", "%s", err.message);
        fyxjn_app_destroy(g_app);
        fyxjn_free_value(o.config_doc);
        return 1;
    }
    if (o.cluster_bind) {
        fyxjn_cluster_config cc;
        memset(&cc, 0, sizeof(cc));
        cc.bind_url = o.cluster_bind;
        cc.advertise_addr = o.cluster_advertise;
        cc.node_name = o.cluster_name;
        cc.http_addr = o.app.listen_url;
        cc.seeds = o.seeds;
        cc.seed_count = o.nseeds;
        g_cluster = fyxjn_cluster_start(g_app, &cc, &err);
        if (g_cluster) fyxjn_app_get(g_app, "/cluster/members", h_cluster, NULL);
        else FYXJN_ERROR("server", "%s", err.message);
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    printf("Server active at: %s (docs: /docs, metrics: /metrics)\nPress Ctrl+C to stop.\n", o.app.listen_url);
    fflush(stdout);

    rc = fyxjn_app_run(g_app);
    if (o.kv_snapshot) { /* With a WAL, the checkpoint also empties the log */
        bool saved = o.kv_wal ? fyxjn_kv_checkpoint(fyxjn_app_kv(g_app), o.kv_snapshot, &err)
                              : fyxjn_kv_save(fyxjn_app_kv(g_app), o.kv_snapshot, &err);
        if (!saved) FYXJN_ERROR("server", "%s", err.message);
    }
    fyxjn_app_destroy(g_app);
    fyxjn_free_value(o.config_doc);
    return rc;
}
