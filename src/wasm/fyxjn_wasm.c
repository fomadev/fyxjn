/*
 * WebAssembly bindings: the pure-C core (no threads, no network) compiled
 * with Emscripten so FyxJn runs in browsers, Node.js and edge workers.
 *
 * Every function takes UTF-8 strings and returns a heap string that the
 * caller releases with fyxjn_wasm_free(). Results are JSON envelopes:
 *   {"ok": true, "result": ...}  or  {"ok": false, "error": {...}}
 */
#include "../../include/fyxjn.h"
#include "../../include/fyxjn_msgpack.h"
#include "../../include/fyxjn_patch.h"
#include "../../include/fyxjn_query.h"
#include "../../include/fyxjn_repair.h"
#include "../../include/fyxjn_schema.h"

#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define EXPORT
#endif

static char* envelope(fyxjn_value* result, const fyxjn_error* err) {
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_bool(o, "ok", err == NULL);
    if (err) {
        fyxjn_value* e = fyxjn_new_object();
        fyxjn_object_set_string(e, "code", fyxjn_error_name(err->code));
        fyxjn_object_set_string(e, "message", err->message);
        fyxjn_object_set_number(e, "line", err->line);
        fyxjn_object_set_number(e, "column", err->column);
        fyxjn_object_set(o, "error", e);
        fyxjn_free_value(result);
    } else {
        fyxjn_object_set(o, "result", result ? result : fyxjn_new_null());
    }
    char* out = fyxjn_serialize(o);
    fyxjn_free_value(o);
    return out;
}

EXPORT const char* fyxjn_wasm_version(void) { return FYXJN_VERSION; }
EXPORT void fyxjn_wasm_free(void* p) { free(p); }

EXPORT char* fyxjn_wasm_format(const char* json, int indent) {
    fyxjn_result r = fyxjn_parse(json);
    if (!r.is_valid) return envelope(NULL, &r.error);
    char* text = indent > 0 ? fyxjn_serialize_pretty(r.root, indent) : fyxjn_serialize(r.root);
    fyxjn_free_value(r.root);
    fyxjn_value* s = fyxjn_new_string(text ? text : "");
    free(text);
    return envelope(s, NULL);
}

EXPORT char* fyxjn_wasm_minify(const char* json) { return fyxjn_wasm_format(json, 0); }

EXPORT char* fyxjn_wasm_validate(const char* json) {
    fyxjn_result r = fyxjn_parse(json);
    if (!r.is_valid) return envelope(NULL, &r.error);
    fyxjn_value* info = fyxjn_new_object();
    fyxjn_object_set_string(info, "type", fyxjn_type_name(r.root->type));
    fyxjn_object_set_number(info, "size", fyxjn_size(r.root));
    fyxjn_free_value(r.root);
    return envelope(info, NULL);
}

EXPORT char* fyxjn_wasm_query(const char* json, const char* path) {
    fyxjn_result r = fyxjn_parse(json);
    if (!r.is_valid) return envelope(NULL, &r.error);
    fyxjn_error err;
    fyxjn_value* matches = fyxjn_query(r.root, path, &err);
    fyxjn_free_value(r.root);
    return matches ? envelope(matches, NULL) : envelope(NULL, &err);
}

EXPORT char* fyxjn_wasm_repair(const char* text) {
    fyxjn_repair_report rep;
    size_t n;
    char* fixed = fyxjn_repair(text, strlen(text), &n, &rep);
    if (!fixed) {
        fyxjn_error err;
        fyxjn_error_clear(&err);
        fyxjn_error_set(&err, FYXJN_ERR_INVALID_ARGUMENT, "no JSON value could be recovered");
        return envelope(NULL, &err);
    }
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_string(o, "json", fixed);
    fyxjn_object_set(o, "report", fyxjn_repair_report_to_value(&rep));
    free(fixed);
    return envelope(o, NULL);
}

EXPORT char* fyxjn_wasm_schema(const char* schema_json, const char* data_json) {
    fyxjn_result s = fyxjn_parse(schema_json);
    if (!s.is_valid) return envelope(NULL, &s.error);
    fyxjn_result d = fyxjn_parse(data_json);
    if (!d.is_valid) { fyxjn_free_value(s.root); return envelope(NULL, &d.error); }
    fyxjn_schema_report rep;
    bool ok = fyxjn_schema_validate(s.root, d.root, &rep);
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_bool(o, "valid", ok);
    fyxjn_object_set(o, "errors", fyxjn_schema_report_to_value(&rep));
    fyxjn_free_value(s.root);
    fyxjn_free_value(d.root);
    return envelope(o, NULL);
}

EXPORT char* fyxjn_wasm_diff(const char* from_json, const char* to_json) {
    fyxjn_result a = fyxjn_parse(from_json);
    if (!a.is_valid) return envelope(NULL, &a.error);
    fyxjn_result b = fyxjn_parse(to_json);
    if (!b.is_valid) { fyxjn_free_value(a.root); return envelope(NULL, &b.error); }
    fyxjn_value* patch = fyxjn_diff(a.root, b.root);
    fyxjn_free_value(a.root);
    fyxjn_free_value(b.root);
    return envelope(patch, NULL);
}

EXPORT char* fyxjn_wasm_msgpack_size(const char* json) {
    size_t n;
    fyxjn_error err;
    uint8_t* bin = fyxjn_json_to_msgpack(json, strlen(json), &n, &err);
    if (!bin) return envelope(NULL, &err);
    free(bin);
    fyxjn_value* o = fyxjn_new_object();
    fyxjn_object_set_number(o, "json_bytes", (double)strlen(json));
    fyxjn_object_set_number(o, "msgpack_bytes", (double)n);
    return envelope(o, NULL);
}
