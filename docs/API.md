# FyxJn API guide

A quick reference of the C API. To learn FyxJn step by step, with explanations and complete programs, read
the full guide: [DOCUMENTATION.md](../DOCUMENTATION.md).

Every module has its own header in `include/`. The core header `fyxjn.h` is all you need for parsing and
building documents. Link with `build/libfyxjn.a`.

## Core (`fyxjn.h`)

### Parsing and errors

```c
fyxjn_result r = fyxjn_parse(json);                  /* NUL-terminated input */
fyxjn_result r = fyxjn_parse_n(buf, len);            /* Explicit length, buffer need not be NUL-terminated */

fyxjn_parse_options o = fyxjn_parse_options_default();
o.max_depth = 64;                                  /* JSON DoS protection */
o.max_input_size = 1 << 20;
o.max_string_length = 4096;
o.max_elements = 10000;
o.flags = FYXJN_PARSE_RELAXED | FYXJN_PARSE_REJECT_DUPLICATE_KEYS;
fyxjn_result r = fyxjn_parse_ex(buf, len, &o);

if (!r.is_valid) {
    /* r.error.code, r.error.line, r.error.column, r.error.offset, r.error.message */
    fprintf(stderr, "%s [%s]\n", r.error.message, fyxjn_error_name(r.error.code));
}
fyxjn_free_value(r.root);
```

The parser keeps no global state: any number of threads can parse at the same time.

### Reading values

```c
fyxjn_get_string(obj, "name");                      /* NULL when absent or not a string */
fyxjn_get_number(obj, "price");  fyxjn_get_int(obj, "id");  fyxjn_get_bool(obj, "active");
fyxjn_get_path(root, "orders[0].items[-1].sku");    /* Dot path, negative indexes from the end */
fyxjn_path_string(root, "user.name", "anonymous");  /* With a fallback */
fyxjn_array_get(arr, i);  fyxjn_size(v);  fyxjn_type_name(v->type);

FYXJN_ARRAY_FOREACH(arr, item) { ... }              /* item: fyxjn_value*, break/continue work */
FYXJN_OBJECT_FOREACH(obj, pair) { ... }             /* pair->key, pair->value */
fyxjn_utf8_validate(text, len, &bad_offset);        /* Strict RFC 3629, SIMD on ASCII runs */
```

### Building and transforming

```c
fyxjn_value* o = fyxjn_new_object();
fyxjn_object_set_string(o, "name", "FyxJn");
fyxjn_value* tags = fyxjn_new_array();
fyxjn_array_push(tags, fyxjn_new_string("fast"));
fyxjn_object_set(o, "tags", tags);                  /* Takes ownership */

char* compact = fyxjn_serialize(o);
char* pretty = fyxjn_serialize_pretty(o, 2);
fyxjn_serialize_options so = {.indent = 0, .sort_keys = true, .escape_unicode = true};
char* canonical = fyxjn_serialize_ex(o, &so, NULL);

fyxjn_value* copy = fyxjn_clone(o);
bool same = fyxjn_equals(o, copy);
```

### Arena allocator

```c
fyxjn_arena* a = fyxjn_arena_create(64 * 1024);
fyxjn_parse_options o = fyxjn_parse_options_default();
o.arena = a;
for (each message) {
    fyxjn_result r = fyxjn_parse_ex(msg, len, &o);   /* No per-node malloc */
    handle(r.root);
    fyxjn_arena_reset(a);                           /* Release everything at once */
}
fyxjn_arena_destroy(a);
```

Arena trees are read-only and must not be passed to `fyxjn_free_value`.

## Logging (`fyxjn_log.h`)

```c
fyxjn_log_set_level(FYXJN_LOG_DEBUG);
fyxjn_log_set_json(true);                           /* {"ts":...,"level":"INFO","module":...,"msg":...} */
FYXJN_INFO("orders", "processed %d orders", n);
```

Compile with `-DFYXJN_LOG_COMPILE_LEVEL=2` to strip TRACE and DEBUG calls from release builds.
`fyxjn_log_set_context(request_id, trace_id)` tags every line of the calling thread (the HTTP layer does it
for each request).

## Struct mapping (`fyxjn_map.h`)

```c
typedef struct { int id; char* name; double score; } User;
static const fyxjn_field user_fields[] = {
    FYXJN_FIELD_INT(User, id, "id", true),
    FYXJN_FIELD_STRING(User, name, "name", true),
    FYXJN_FIELD_DOUBLE(User, score, "score", false),
};
User u = {0};
fyxjn_error err;
if (fyxjn_map_parse(json, user_fields, FYXJN_FIELDS_COUNT(user_fields), &u, &err)) { ... }
char* back = fyxjn_struct_to_json(&u, user_fields, FYXJN_FIELDS_COUNT(user_fields), 2);
fyxjn_map_free(&u, user_fields, FYXJN_FIELDS_COUNT(user_fields));
```

Field kinds: `INT`, `INT64`, `DOUBLE`, `FLOAT`, `BOOL`, `STRING` (heap copy), `STRBUF` (fixed buffer),
`OBJECT` (nested table) and `VALUE` (any JSON, e.g. arrays). `fyxjn gen-struct` writes these tables for you.

## JSON Schema (`fyxjn_schema.h`)

```c
fyxjn_schema_report rep;
if (!fyxjn_schema_validate(schema, doc, &rep))
    for (int i = 0; i < rep.count; i++)
        printf("%s [%s] %s\n", rep.issues[i].path, rep.issues[i].keyword, rep.issues[i].message);
```

## FyxQuery / JSONPath (`fyxjn_query.h`)

```c
fyxjn_value* titles = fyxjn_query(root, "$.store.book[?(@.price < 10 && @.category == 'fiction')].title", &err);
const fyxjn_value* first = fyxjn_query_first(root, "$..isbn", &err);
fyxjn_compiled_query* q = fyxjn_query_compile("$..price", &err);   /* Compile once, run many times */
fyxjn_query_exec(q, root, callback, user);
fyxjn_query_free(q);
```

## Patch and diff (`fyxjn_patch.h`)

```c
fyxjn_value* ops = fyxjn_diff(previous, current);   /* RFC 6902 */
fyxjn_patch_apply(&doc, ops, &err);                /* Atomic: doc unchanged on failure */
fyxjn_value* delta = fyxjn_merge_diff(previous, current);  /* RFC 7396 */
doc = fyxjn_merge_patch(doc, delta);
fyxjn_pointer_get(doc, "/store/book/0/title");     /* RFC 6901 */
```

## MessagePack (`fyxjn_msgpack.h`)

```c
size_t n;
uint8_t* bin = fyxjn_msgpack_encode(doc, &n);
fyxjn_value* back = fyxjn_msgpack_decode(bin, n, &err);
```

## Zero-copy view (`fyxjn_view.h`)

```c
fyxjn_tok tokens[256];
fyxjn_view v = {0};
if (fyxjn_view_parse(&v, buf, len, tokens, 256, &err)) {     /* No heap allocation */
    size_t t = fyxjn_view_path(&v, "user.name");
    if (fyxjn_view_eq(&v, t, "Ada")) { ... }
    size_t n; const char* raw = fyxjn_view_raw(&v, t, &n);   /* Points into buf */
}
```

## Streaming (`fyxjn_sax.h`)

```c
fyxjn_sax_handler h = {0};
h.on_key = my_key; h.on_number = my_number;
fyxjn_sax_options o = {.multi_document = true};             /* NDJSON */
fyxjn_sax* s = fyxjn_sax_create(&h, user, &o);
while ((n = read(fd, chunk, sizeof chunk)) > 0) fyxjn_sax_feed(s, chunk, n);
fyxjn_sax_finish(s);
fyxjn_sax_destroy(s);
```

## Repair (`fyxjn_repair.h`)

```c
fyxjn_repair_report rep;
char* fixed = fyxjn_repair(text, len, NULL, &rep);          /* Valid compact JSON or NULL */
fyxjn_result r = fyxjn_parse_lenient(text, len, &rep);       /* Strict first, repair as a fallback */
```

## The Guardian (`fyxjn_gate.h`)

```c
fyxjn_gate_policy p = fyxjn_gate_policy_strict();
fyxjn_gate_verdict v;
if (!fyxjn_gate_check(body, len, &p, &v)) reject(v.reason, v.error.message);
```

## Reliability (`fyxjn_reliability.h`)

```c
fyxjn_result r = fyxjn_parse_verified(buf, len, NULL);      /* Two parses compared, FYXJN_ERR_INTEGRITY on mismatch */
fyxjn_tmr* t = fyxjn_tmr_create(config);
const fyxjn_value* safe = fyxjn_tmr_read(t, &repaired);     /* Majority vote, repairs the odd replica */
uint64_t sum = fyxjn_checksum(doc);
```

## Thread pool (`fyxjn_pool.h`), key-value store (`fyxjn_kv.h`), metrics (`fyxjn_metrics.h`)

```c
fyxjn_pool* pool = fyxjn_pool_create(0, 1024);              /* One worker per CPU */
fyxjn_pool_submit(pool, task, arg);                         /* false when the queue is full */

fyxjn_kv* kv = fyxjn_kv_create(0);
fyxjn_kv_set(kv, "session:42", value, 30 * 60 * 1000);      /* 30 minute TTL */
fyxjn_kv_incr(kv, "hits", 1, &total);
fyxjn_kv_save(kv, "store.json", &err);
fyxjn_kv_wal_open(kv, "store.wal", false, &err);            /* Replay, then log every change */
fyxjn_kv_checkpoint(kv, "store.json", &err);                /* Snapshot + empty log */

fyxjn_metrics* m = fyxjn_metrics_create();
fyxjn_metric_inc(fyxjn_metrics_counter(m, "orders_total", "Orders", "region=\"eu\""));
char* text = fyxjn_metrics_render(m);                       /* Prometheus exposition format */
```

## IPC (`fyxjn_ipc.h`)

```c
fyxjn_ipc* srv = fyxjn_ipc_listen("/tmp/fyxjn.sock", &err);
fyxjn_ipc* ch = fyxjn_ipc_accept(srv, -1, &err);
fyxjn_value* msg = fyxjn_ipc_recv_json(ch, 1000, &err);

fyxjn_shm* ring = fyxjn_shm_create("feed", 1 << 20, &err);  /* Producer */
fyxjn_shm_write(ring, data, len);
fyxjn_shm* in = fyxjn_shm_open("feed", &err);               /* Consumer, another process */
char* next = fyxjn_shm_read(in, &len);
```

## Web framework and HTTP client (`fyxjn_http.h`)

```c
fyxjn_app_config cfg = fyxjn_app_config_default();
cfg.listen_url = "http://0.0.0.0:8080";
cfg.tls_cert_file = "cert.pem";  cfg.tls_key_file = "key.pem";   /* Optional HTTPS */
fyxjn_app* app = fyxjn_app_create(&cfg);

fyxjn_route_doc doc = {.summary = "Create an order", .tag = "orders",
                      .request_schema = "{\"type\":\"object\",\"required\":[\"sku\"]}"};
fyxjn_app_route_ex(app, "POST", "/api/orders", create_order, NULL, FYXJN_ROUTE_ASYNC, &doc);
fyxjn_app_use(app, auth_middleware, NULL);
fyxjn_app_run(app);
```

Hardening settings: `rate_limit_rps` / `rate_limit_burst` (429 per client), `idle_timeout_ms` (60 s),
`security_headers` and `request_id` (both on by default).

Handlers read `fyxjn_req_param`, `fyxjn_req_query`, `fyxjn_req_header`, `fyxjn_req_json` (parsed lazily
with the configured limits), `fyxjn_req_id`, `fyxjn_req_trace_id` and `fyxjn_req_traceparent`, and answer with `fyxjn_res_json`, `fyxjn_res_text`, `fyxjn_res_bytes` or
`fyxjn_res_error`. Built-in routes: `/health`, `/ready`, `/metrics`, `/api/metrics`, `/openapi.json`, `/docs`.

```c
fyxjn_http_response resp;
if (fyxjn_http_post_json("https://api.example.com/v1/items", body, 5000, &resp, &err)) {
    fyxjn_value* json = fyxjn_http_response_json(&resp, &err);
    fyxjn_http_response_free(&resp);
}
```

Set `fyxjn_http_options.ca_file` to verify server certificates.

## Plugins (`fyxjn_plugin.h`) and clustering (`fyxjn_cluster.h`)

See `examples/plugin_hello/hello_plugin.c` for a complete plugin and [SERVER.md](SERVER.md) for the
cluster options.

## WebAssembly (`src/wasm`)

`make wasm` builds `fyxjn.js`, `fyxjn.wasm` and the TypeScript definitions `fyxjn.d.ts`. The exported
`fyxjn_wasm_*` functions take UTF-8 strings and return a JSON envelope (`{"ok": true, "result": ...}` or
`{"ok": false, "error": {...}}`) freed with `_fyxjn_wasm_free`. This surface, like the C API, is stable
within a major version: functions may be added, existing signatures do not change.
