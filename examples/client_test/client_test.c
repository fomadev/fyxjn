/*
 * HTTP client example: builds a JSON message with the builder API and posts
 * it to the FastAPI service in main.py (uvicorn main:app --port 8000).
 */
#include "../../include/fyxjn.h"
#include "../../include/fyxjn_http.h"

#include <stdio.h>

int main(int argc, char** argv) {
    const char* base = argc > 1 ? argv[1] : "http://localhost:8000";
    char url[256];

    /* 1. Message created with the FyxJn builder API */
    fyxjn_value* msg = fyxjn_new_object();
    fyxjn_object_set_string(msg, "texte", "Hello from FyxJn v" FYXJN_VERSION "!");

    /* 2. POST it with the native HTTP client */
    snprintf(url, sizeof(url), "%s/envoyer", base);
    fyxjn_http_response resp;
    fyxjn_error err;
    if (!fyxjn_http_post_json(url, msg, 5000, &resp, &err)) {
        fprintf(stderr, "Connection error: %s\n", err.message);
        fyxjn_free_value(msg);
        return 1;
    }
    printf("Python server response (%d): %s\n", resp.status, resp.body);
    fyxjn_http_response_free(&resp);

    /* 3. Read the list back and walk it */
    snprintf(url, sizeof(url), "%s/messages", base);
    if (fyxjn_http_get(url, 5000, &resp, &err)) {
        fyxjn_value* data = fyxjn_http_response_json(&resp, &err);
        fyxjn_value* list = fyxjn_get_member(data, "messages");
        for (int i = 0; i < fyxjn_size(list); i++) printf("  - %s\n", fyxjn_array_get(list, i)->as.string);
        fyxjn_free_value(data);
        fyxjn_http_response_free(&resp);
    }
    fyxjn_free_value(msg);
    return 0;
}
