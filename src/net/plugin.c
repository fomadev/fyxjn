#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "app_internal.h"
#include "../../include/fyxjn_log.h"
#include "../core/internal.h"

#include <stdio.h>
#include <string.h>

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

/* --- Host function table --- */

static void host_free(void* p) { free(p); }

void fyxjn_host_api_init(fyxjn_app* app) {
    fyxjn_host_api* a = &app->host_api;
    memset(a, 0, sizeof(*a));
    a->api_version = FYXJN_PLUGIN_API_VERSION;
    a->engine_version = FYXJN_VERSION;
    a->route = fyxjn_app_route_ex;
    a->use = fyxjn_app_use;
    a->req_param = fyxjn_req_param;
    a->req_header = fyxjn_req_header;
    a->req_query = fyxjn_req_query;
    a->req_json = fyxjn_req_json;
    a->res_json = fyxjn_res_json;
    a->res_text = fyxjn_res_text;
    a->res_error = fyxjn_res_error;
    a->res_header = fyxjn_res_header;
    a->parse = fyxjn_parse_ex;
    a->serialize = fyxjn_serialize;
    a->free_value = fyxjn_free_value;
    a->new_object = fyxjn_new_object;
    a->new_array = fyxjn_new_array;
    a->new_string = fyxjn_new_string;
    a->new_number = fyxjn_new_number;
    a->new_bool = fyxjn_new_bool;
    a->new_null = fyxjn_new_null;
    a->object_set = fyxjn_object_set;
    a->array_push = fyxjn_array_push;
    a->get_path = fyxjn_get_path;
    a->free_mem = host_free;
    a->log = fyxjn_log_write;
    a->kv = app->kv;
    a->kv_set = fyxjn_kv_set;
    a->kv_get = fyxjn_kv_get;
    a->metrics = app->metrics;
    a->counter = fyxjn_metrics_counter;
    a->metric_inc = fyxjn_metric_inc;
}

const fyxjn_host_api* fyxjn_host_api_get(fyxjn_app* app) { return app ? &app->host_api : NULL; }

/* --- Dynamic loading --- */

static void* lib_open(const char* path, char* why, size_t n) {
#if defined(_WIN32)
    HMODULE h = LoadLibraryA(path);
    if (!h) snprintf(why, n, "LoadLibrary failed (error %lu)", GetLastError());
    return (void*)h;
#else
    void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) snprintf(why, n, "%s", dlerror());
    return h;
#endif
}

static void* lib_sym(void* lib, const char* name) {
#if defined(_WIN32)
    return (void*)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

static void lib_close(void* lib) {
#if defined(_WIN32)
    FreeLibrary((HMODULE)lib);
#else
    dlclose(lib);
#endif
}

bool fyxjn_app_load_plugin(fyxjn_app* app, const char* path, fyxjn_error* err) {
    fyxjn_error_clear(err);
    if (!app || !path) { fyxjn_error_set(err, FYXJN_ERR_NULL_INPUT, NULL); return false; }
    char why[256] = "";
    void* lib = lib_open(path, why, sizeof(why));
    if (!lib) { fyxjn_error_set(err, FYXJN_ERR_PLUGIN, "cannot load '%s': %s", path, why); return false; }

    fyxjn_plugin_describe_fn describe;
    fyxjn_plugin_init_fn init;
    fyxjn_plugin_shutdown_fn shutdown;
    /* Object-to-function pointer conversion through memcpy keeps ISO C happy. */
    void* sym = lib_sym(lib, "fyxjn_plugin_describe");
    memcpy(&describe, &sym, sizeof(sym));
    sym = lib_sym(lib, "fyxjn_plugin_init");
    memcpy(&init, &sym, sizeof(sym));
    sym = lib_sym(lib, "fyxjn_plugin_shutdown");
    memcpy(&shutdown, &sym, sizeof(sym));

    if (!describe || !init) {
        lib_close(lib);
        fyxjn_error_set(err, FYXJN_ERR_PLUGIN, "'%s' does not export fyxjn_plugin_describe/fyxjn_plugin_init", path);
        return false;
    }
    const fyxjn_plugin_meta* meta = describe();
    if (!meta || meta->api_version != FYXJN_PLUGIN_API_VERSION) {
        lib_close(lib);
        fyxjn_error_set(err, FYXJN_ERR_PLUGIN, "'%s' targets plugin API %d, host provides %d", path,
                       meta ? meta->api_version : -1, FYXJN_PLUGIN_API_VERSION);
        return false;
    }
    int rc = init(app, &app->host_api);
    if (rc != 0) {
        lib_close(lib);
        fyxjn_error_set(err, FYXJN_ERR_PLUGIN, "plugin '%s' failed to initialize (code %d)", meta->name, rc);
        return false;
    }
    fyxjn_plugin_slot* g = realloc(app->plugins, sizeof(fyxjn_plugin_slot) * (size_t)(app->nplugins + 1));
    if (!g) {
        if (shutdown) shutdown();
        lib_close(lib);
        fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL);
        return false;
    }
    app->plugins = g;
    fyxjn_plugin_slot* slot = &app->plugins[app->nplugins++];
    slot->lib = lib;
    slot->path = fyxjn_strdup(path);
    slot->meta = meta;
    slot->shutdown = shutdown;
    FYXJN_INFO("plugin", "loaded %s %s (%s)", meta->name ? meta->name : "?", meta->version ? meta->version : "?",
              meta->description ? meta->description : path);
    return true;
}

void fyxjn_plugins_unload(fyxjn_app* app) {
    for (int i = app->nplugins - 1; i >= 0; i--) {
        fyxjn_plugin_slot* s = &app->plugins[i];
        if (s->shutdown) s->shutdown();
        lib_close(s->lib);
        free(s->path);
    }
    free(app->plugins);
    app->plugins = NULL;
    app->nplugins = 0;
}
