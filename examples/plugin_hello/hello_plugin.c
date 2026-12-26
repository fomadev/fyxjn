/*
 * Example plugin. Build: `make plugin`, load it with
 *   fyxjn-server --plugin build/plugins/hello_plugin.so   (.dll on Windows)
 * It adds GET /hello/:name and POST /hello/echo without recompiling FyxJn.
 */
#include "fyxjn_plugin.h"

#include <stdio.h>

static const fyxjn_host_api* api = NULL;

static void hello(fyxjn_request* req, fyxjn_response* res) {
    char greeting[160];
    snprintf(greeting, sizeof(greeting), "Hello %s, from a dynamically loaded plugin!", api->req_param(req, "name"));
    fyxjn_value* o = api->new_object();
    api->object_set(o, "message", api->new_string(greeting));
    api->object_set(o, "plugin", api->new_string("hello"));
    api->res_json(res, 200, o);
}

static void echo(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* body = api->req_json(req);
    if (!body) {
        api->res_error(res, 400, "invalid_json", "expected a JSON body");
        return;
    }
    fyxjn_value* o = api->new_object();
    api->object_set(o, "echo", api->parse(req->body, req->body_len, NULL).root);
    api->res_json(res, 200, o);
}

FYXJN_PLUGIN_EXPORT const fyxjn_plugin_meta* fyxjn_plugin_describe(void) {
    static const fyxjn_plugin_meta meta = {"hello", "1.0.0", "Greeting routes demo plugin", FYXJN_PLUGIN_API_VERSION};
    return &meta;
}

FYXJN_PLUGIN_EXPORT int fyxjn_plugin_init(fyxjn_app* app, const fyxjn_host_api* host) {
    api = host;
    fyxjn_route_doc doc = {"Greeting served by the hello plugin", NULL, "plugins", NULL, NULL};
    if (!api->route(app, "GET", "/hello/:name", hello, NULL, 0, &doc)) return 1;
    doc.summary = "Echo a JSON body (hello plugin)";
    if (!api->route(app, "POST", "/hello/echo", echo, NULL, 0, &doc)) return 1;
    api->log(FYXJN_LOG_INFO, "hello-plugin", __FILE__, __LINE__, "routes registered");
    return 0;
}

FYXJN_PLUGIN_EXPORT void fyxjn_plugin_shutdown(void) { api = NULL; }
