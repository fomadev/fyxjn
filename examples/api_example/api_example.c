/*
 * API example: a tiny service consumed by index.html / script.js.
 * Build with `make examples`, run build/examples/api_example, then open
 * examples/api_example/index.html in a browser.
 */
#include "../../include/fyxjn.h"
#include "../../include/fyxjn_http.h"

#include <stdio.h>
#include <string.h>

/* POST /api/greet {"name": "..."} -> {"message": "...", "status": "success"} */
static void greet(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* body = fyxjn_req_json(req);
    if (!body) {
        fyxjn_res_error(res, 400, "invalid_json", fyxjn_req_json_error(req)->message);
        return;
    }
    const char* name = fyxjn_get_string(body, "name");
    char message[256];
    snprintf(message, sizeof(message), "Hello %s, FyxJn v%s was waiting for you!", name ? name : "Unknown", FYXJN_VERSION);

    fyxjn_value* out = fyxjn_new_object();
    fyxjn_object_set_string(out, "message", message);
    fyxjn_object_set_string(out, "status", "success");
    fyxjn_res_json(res, 200, out);
}

/* GET /api/user/:id shows route parameters. */
static void get_user(fyxjn_request* req, fyxjn_response* res) {
    fyxjn_value* out = fyxjn_new_object();
    fyxjn_object_set_string(out, "id", fyxjn_req_param(req, "id"));
    fyxjn_object_set_string(out, "role", "explorer");
    fyxjn_res_json(res, 200, out);
}

int main(void) {
    fyxjn_app_config cfg = fyxjn_app_config_default();
    cfg.listen_url = "http://0.0.0.0:8081";
    cfg.title = "FyxJn greeting API";
    cfg.cors = true; /* The page is opened from file:// */

    fyxjn_app* app = fyxjn_app_create(&cfg);
    fyxjn_route_doc doc = {"Greets the caller", NULL, "demo", "{\"type\":\"object\",\"required\":[\"name\"]}", NULL};
    fyxjn_app_route_ex(app, "POST", "/api/greet", greet, NULL, FYXJN_ROUTE_ASYNC, &doc);
    fyxjn_app_get(app, "/api/user/:id", get_user, NULL);

    printf("FyxJn API server for JS started on http://localhost:8081 (docs: /docs)\n");
    int rc = fyxjn_app_run(app);
    fyxjn_app_destroy(app);
    return rc;
}
