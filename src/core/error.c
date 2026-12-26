#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "../../include/fyxjn.h"
#include "scan.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* --- Error catalogue --- */

static const struct {
    const char* name;
    const char* message;
} error_table[FYXJN_ERR_COUNT] = {
    [FYXJN_OK]                   = {"OK", "success"},
    [FYXJN_ERR_NULL_INPUT]       = {"NULL_INPUT", "input is NULL"},
    [FYXJN_ERR_OUT_OF_MEMORY]    = {"OUT_OF_MEMORY", "out of memory"},
    [FYXJN_ERR_UNEXPECTED_EOF]   = {"UNEXPECTED_EOF", "unexpected end of input"},
    [FYXJN_ERR_UNEXPECTED_CHAR]  = {"UNEXPECTED_CHAR", "unexpected character"},
    [FYXJN_ERR_INVALID_LITERAL]  = {"INVALID_LITERAL", "invalid literal (expected true, false or null)"},
    [FYXJN_ERR_INVALID_NUMBER]   = {"INVALID_NUMBER", "invalid number"},
    [FYXJN_ERR_INVALID_STRING]   = {"INVALID_STRING", "invalid or unterminated string"},
    [FYXJN_ERR_INVALID_ESCAPE]   = {"INVALID_ESCAPE", "invalid escape sequence"},
    [FYXJN_ERR_INVALID_UNICODE]  = {"INVALID_UNICODE", "invalid \\u escape or surrogate pair"},
    [FYXJN_ERR_INVALID_UTF8]     = {"INVALID_UTF8", "invalid UTF-8 byte sequence"},
    [FYXJN_ERR_CONTROL_CHAR]     = {"CONTROL_CHAR", "unescaped control character in string"},
    [FYXJN_ERR_TRAILING_DATA]    = {"TRAILING_DATA", "unexpected data after the JSON value"},
    [FYXJN_ERR_DUPLICATE_KEY]    = {"DUPLICATE_KEY", "duplicate object key"},
    [FYXJN_ERR_DEPTH_LIMIT]      = {"DEPTH_LIMIT", "maximum nesting depth exceeded"},
    [FYXJN_ERR_SIZE_LIMIT]       = {"SIZE_LIMIT", "input exceeds the maximum allowed size"},
    [FYXJN_ERR_STRING_LIMIT]     = {"STRING_LIMIT", "string exceeds the maximum allowed length"},
    [FYXJN_ERR_ELEMENT_LIMIT]    = {"ELEMENT_LIMIT", "container exceeds the maximum number of elements"},
    [FYXJN_ERR_TYPE_MISMATCH]    = {"TYPE_MISMATCH", "value has an unexpected type"},
    [FYXJN_ERR_NOT_FOUND]        = {"NOT_FOUND", "value not found"},
    [FYXJN_ERR_MISSING_FIELD]    = {"MISSING_FIELD", "required field is missing"},
    [FYXJN_ERR_SCHEMA_VIOLATION] = {"SCHEMA_VIOLATION", "document does not match the schema"},
    [FYXJN_ERR_INVALID_SCHEMA]   = {"INVALID_SCHEMA", "invalid schema"},
    [FYXJN_ERR_INVALID_QUERY]    = {"INVALID_QUERY", "invalid query expression"},
    [FYXJN_ERR_INVALID_POINTER]  = {"INVALID_POINTER", "invalid JSON pointer"},
    [FYXJN_ERR_PATCH_FAILED]     = {"PATCH_FAILED", "patch operation failed"},
    [FYXJN_ERR_TEST_FAILED]      = {"TEST_FAILED", "patch test operation failed"},
    [FYXJN_ERR_MSGPACK]          = {"MSGPACK", "invalid MessagePack data"},
    [FYXJN_ERR_INTEGRITY]        = {"INTEGRITY", "integrity check failed (shadow execution mismatch)"},
    [FYXJN_ERR_IO]               = {"IO", "input/output error"},
    [FYXJN_ERR_NETWORK]          = {"NETWORK", "network error"},
    [FYXJN_ERR_TIMEOUT]          = {"TIMEOUT", "operation timed out"},
    [FYXJN_ERR_TLS]              = {"TLS", "TLS error"},
    [FYXJN_ERR_QUEUE_FULL]       = {"QUEUE_FULL", "work queue is full"},
    [FYXJN_ERR_PLUGIN]           = {"PLUGIN", "plugin error"},
    [FYXJN_ERR_UNSUPPORTED]      = {"UNSUPPORTED", "operation not supported on this platform"},
    [FYXJN_ERR_INVALID_ARGUMENT] = {"INVALID_ARGUMENT", "invalid argument"},
};

const char* fyxjn_strerror(fyxjn_error_code code) {
    if ((int)code < 0 || code >= FYXJN_ERR_COUNT) return "unknown error";
    return error_table[code].message;
}

const char* fyxjn_error_name(fyxjn_error_code code) {
    if ((int)code < 0 || code >= FYXJN_ERR_COUNT) return "UNKNOWN";
    return error_table[code].name;
}

void fyxjn_error_clear(fyxjn_error* err) {
    if (!err) return;
    memset(err, 0, sizeof(*err));
}

void fyxjn_error_set(fyxjn_error* err, fyxjn_error_code code, const char* fmt, ...) {
    if (!err) return;
    err->code = code;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err->message, sizeof(err->message), fmt, ap);
        va_end(ap);
    } else {
        snprintf(err->message, sizeof(err->message), "%s", fyxjn_strerror(code));
    }
}

/* --- File helper --- */

char* fyxjn_read_file(const char* path, size_t* out_len, fyxjn_error* err) {
    if (out_len) *out_len = 0;
    if (!path) { fyxjn_error_set(err, FYXJN_ERR_NULL_INPUT, NULL); return NULL; }
    FILE* f = strcmp(path, "-") == 0 ? stdin : fopen(path, "rb");
    if (!f) {
        fyxjn_error_set(err, FYXJN_ERR_IO, "cannot open '%s': %s", path, strerror(errno));
        return NULL;
    }
    size_t cap = 65536, len = 0;
    char* data = malloc(cap);
    while (data) {
        size_t n = fread(data + len, 1, cap - len - 1, f);
        len += n;
        if (n == 0) break;
        if (cap - len - 1 == 0) {
            char* grown = realloc(data, cap * 2);
            if (!grown) { free(data); data = NULL; break; }
            data = grown;
            cap *= 2;
        }
    }
    bool failed = ferror(f) != 0;
    if (f != stdin) fclose(f);
    if (!data) { fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL); return NULL; }
    if (failed) {
        free(data);
        fyxjn_error_set(err, FYXJN_ERR_IO, "failed to read '%s'", path);
        return NULL;
    }
    data[len] = '\0';
    if (out_len) *out_len = len;
    return data;
}

/* --- Library information --- */

const char* fyxjn_version(void) { return FYXJN_VERSION; }

const char* fyxjn_simd_backend(void) {
#if defined(FYXJN_SIMD_SSE2)
    return "sse2";
#elif defined(FYXJN_SIMD_NEON)
    return "neon";
#else
    return "scalar";
#endif
}

const char* fyxjn_build_features(void) {
    return "core,schema,query,patch,msgpack,view,sax,repair,gate,reliability,arena"
#if !defined(FYXJN_NO_THREADS)
           ",threads"
#endif
#if defined(FYXJN_SIMD_SSE2)
           ",simd-sse2"
#elif defined(FYXJN_SIMD_NEON)
           ",simd-neon"
#endif
#if defined(FYXJN_WITH_NET)
           ",http,router,client,tls,metrics,kv,plugins,ipc,cluster"
#endif
        ;
}
