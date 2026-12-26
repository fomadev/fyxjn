/*
 * Plugin ABI: extend a running FyxJn server with shared libraries (.so on
 * Linux/macOS, .dll on Windows) without recompiling the core.
 *
 * The host passes a function table, so plugins do not need to link against
 * FyxJn at all. A plugin exports:
 *
 *   FYXJN_PLUGIN_EXPORT const fyxjn_plugin_meta* fyxjn_plugin_describe(void);
 *   FYXJN_PLUGIN_EXPORT int  fyxjn_plugin_init(fyxjn_app* app, const fyxjn_host_api* api);   0 = success
 *   FYXJN_PLUGIN_EXPORT void fyxjn_plugin_shutdown(void);                                  optional
 */
#ifndef FYXJN_PLUGIN_H
#define FYXJN_PLUGIN_H

#include "fyxjn_http.h"
#include "fyxjn_log.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FYXJN_PLUGIN_API_VERSION 2

#if defined(_WIN32)
#define FYXJN_PLUGIN_EXPORT __declspec(dllexport)
#else
#define FYXJN_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

typedef struct {
    const char* name;
    const char* version;
    const char* description;
    int api_version; /* Must be FYXJN_PLUGIN_API_VERSION */
} fyxjn_plugin_meta;

typedef struct fyxjn_host_api {
    int api_version;
    const char* engine_version;

    /* Routing */
    bool (*route)(fyxjn_app* app, const char* method, const char* pattern, fyxjn_handler h, void* user,
                  unsigned flags, const fyxjn_route_doc* doc);
    void (*use)(fyxjn_app* app, fyxjn_middleware mw, void* user);

    /* Requests and responses */
    const char* (*req_param)(const fyxjn_request* req, const char* name);
    const char* (*req_header)(const fyxjn_request* req, const char* name);
    bool (*req_query)(const fyxjn_request* req, const char* name, char* out, size_t out_size);
    fyxjn_value* (*req_json)(fyxjn_request* req);
    void (*res_json)(fyxjn_response* res, int status, fyxjn_value* body);
    void (*res_text)(fyxjn_response* res, int status, const char* content_type, const char* text);
    void (*res_error)(fyxjn_response* res, int status, const char* code, const char* message);
    void (*res_header)(fyxjn_response* res, const char* name, const char* value);

    /* JSON */
    fyxjn_result (*parse)(const char* json, size_t len, const fyxjn_parse_options* opts);
    char* (*serialize)(const fyxjn_value* v);
    void (*free_value)(fyxjn_value* v);
    fyxjn_value* (*new_object)(void);
    fyxjn_value* (*new_array)(void);
    fyxjn_value* (*new_string)(const char* s);
    fyxjn_value* (*new_number)(double n);
    fyxjn_value* (*new_bool)(bool b);
    fyxjn_value* (*new_null)(void);
    bool (*object_set)(fyxjn_value* obj, const char* key, fyxjn_value* val);
    bool (*array_push)(fyxjn_value* arr, fyxjn_value* item);
    fyxjn_value* (*get_path)(const fyxjn_value* root, const char* path);
    void (*free_mem)(void* p); /* Releases buffers returned by serialize() */

    /* Shared services */
    void (*log)(fyxjn_log_level level, const char* module, const char* file, int line, const char* fmt, ...);
    fyxjn_kv* kv;
    bool (*kv_set)(fyxjn_kv* kv, const char* key, const fyxjn_value* value, uint64_t ttl_ms);
    fyxjn_value* (*kv_get)(fyxjn_kv* kv, const char* key);
    fyxjn_metrics* metrics;
    fyxjn_metric* (*counter)(fyxjn_metrics* m, const char* name, const char* help, const char* labels);
    void (*metric_inc)(fyxjn_metric* metric);
} fyxjn_host_api;

typedef const fyxjn_plugin_meta* (*fyxjn_plugin_describe_fn)(void);
typedef int (*fyxjn_plugin_init_fn)(fyxjn_app* app, const fyxjn_host_api* api);
typedef void (*fyxjn_plugin_shutdown_fn)(void);

/* The table handed to plugins (also usable by embedders). */
const fyxjn_host_api* fyxjn_host_api_get(fyxjn_app* app);

#ifdef __cplusplus
}
#endif

#endif
