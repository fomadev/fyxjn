/*
 * FyxJn Engine - high-performance JSON engine and micro-service framework in pure C.
 *
 * Core API: values, parsing, serialization, errors, dot-path access and the
 * arena allocator. Every module header (fyxjn_*.h) builds on these types.
 */
#ifndef FYXJN_H
#define FYXJN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Version --- */

#define FYXJN_VERSION_MAJOR 3
#define FYXJN_VERSION_MINOR 0
#define FYXJN_VERSION_PATCH 0
#define FYXJN_VERSION "3.0.0"

/* --- Default limits (JSON Denial-of-Service protection) --- */

#define FYXJN_DEFAULT_MAX_DEPTH 512

/* --- Error codes --- */

typedef enum {
    FYXJN_OK = 0,
    FYXJN_ERR_NULL_INPUT,
    FYXJN_ERR_OUT_OF_MEMORY,
    FYXJN_ERR_UNEXPECTED_EOF,
    FYXJN_ERR_UNEXPECTED_CHAR,
    FYXJN_ERR_INVALID_LITERAL,
    FYXJN_ERR_INVALID_NUMBER,
    FYXJN_ERR_INVALID_STRING,
    FYXJN_ERR_INVALID_ESCAPE,
    FYXJN_ERR_INVALID_UNICODE,
    FYXJN_ERR_INVALID_UTF8,
    FYXJN_ERR_CONTROL_CHAR,
    FYXJN_ERR_TRAILING_DATA,
    FYXJN_ERR_DUPLICATE_KEY,
    FYXJN_ERR_DEPTH_LIMIT,
    FYXJN_ERR_SIZE_LIMIT,
    FYXJN_ERR_STRING_LIMIT,
    FYXJN_ERR_ELEMENT_LIMIT,
    FYXJN_ERR_TYPE_MISMATCH,
    FYXJN_ERR_NOT_FOUND,
    FYXJN_ERR_MISSING_FIELD,
    FYXJN_ERR_SCHEMA_VIOLATION,
    FYXJN_ERR_INVALID_SCHEMA,
    FYXJN_ERR_INVALID_QUERY,
    FYXJN_ERR_INVALID_POINTER,
    FYXJN_ERR_PATCH_FAILED,
    FYXJN_ERR_TEST_FAILED,
    FYXJN_ERR_MSGPACK,
    FYXJN_ERR_INTEGRITY,
    FYXJN_ERR_IO,
    FYXJN_ERR_NETWORK,
    FYXJN_ERR_TIMEOUT,
    FYXJN_ERR_TLS,
    FYXJN_ERR_QUEUE_FULL,
    FYXJN_ERR_PLUGIN,
    FYXJN_ERR_UNSUPPORTED,
    FYXJN_ERR_INVALID_ARGUMENT,
    FYXJN_ERR_COUNT
} fyxjn_error_code;

/* Detailed error: what failed and exactly where in the input. */
typedef struct {
    fyxjn_error_code code;
    size_t offset;      /* Byte offset in the input (0 when not applicable) */
    int line;           /* 1-based line, 0 when not applicable */
    int column;         /* 1-based column (in bytes) */
    char message[160];  /* Human-readable description */
} fyxjn_error;

const char* fyxjn_strerror(fyxjn_error_code code);   /* "maximum nesting depth exceeded" */
const char* fyxjn_error_name(fyxjn_error_code code); /* "DEPTH_LIMIT" */
void        fyxjn_error_clear(fyxjn_error* err);
void        fyxjn_error_set(fyxjn_error* err, fyxjn_error_code code, const char* fmt, ...);

/* --- Values --- */

typedef enum {
    FYXJN_NULL,
    FYXJN_BOOL,
    FYXJN_NUMBER,
    FYXJN_STRING,
    FYXJN_ARRAY,
    FYXJN_OBJECT
} fyxjn_type;

typedef struct fyxjn_value fyxjn_value;
typedef struct fyxjn_arena fyxjn_arena;

typedef struct fyxjn_pair {
    char* key;
    fyxjn_value* value;
    struct fyxjn_pair* next;
} fyxjn_pair;

struct fyxjn_value {
    fyxjn_type type;
    unsigned flags; /* Internal (arena ownership). Build values with the fyxjn_new_* API. */
    union {
        bool boolean;
        double number;
        char* string;
        struct {
            fyxjn_value** items;
            int count;
            int capacity;
        } array;
        struct {
            fyxjn_pair* pairs;
            int count;
        } object;
    } as;
};

/* Universal result: the data and a precise error, like Result<T, E>. */
typedef struct {
    bool is_valid;
    const char* error_msg; /* Static description, NULL on success (1.x compatible) */
    fyxjn_value* root;
    fyxjn_error error;
} fyxjn_result;

/* --- Parsing --- */

#define FYXJN_PARSE_ALLOW_COMMENTS        (1u << 0) /* Accept // and block comments */
#define FYXJN_PARSE_ALLOW_TRAILING_COMMAS (1u << 1) /* Accept [1,2,] and {"a":1,} */
#define FYXJN_PARSE_REJECT_DUPLICATE_KEYS (1u << 2) /* Fail on {"a":1,"a":2} */
#define FYXJN_PARSE_RELAXED (FYXJN_PARSE_ALLOW_COMMENTS | FYXJN_PARSE_ALLOW_TRAILING_COMMAS)

typedef struct {
    unsigned flags;
    int max_depth;            /* 0 = FYXJN_DEFAULT_MAX_DEPTH */
    size_t max_input_size;    /* Bytes, 0 = unlimited */
    size_t max_string_length; /* Bytes per string, 0 = unlimited */
    size_t max_elements;      /* Items per array/object, 0 = unlimited */
    fyxjn_arena* arena;        /* Allocate the tree in this arena (read-only tree,
                                 released with the arena, never fyxjn_free_value) */
} fyxjn_parse_options;

fyxjn_parse_options fyxjn_parse_options_default(void);

fyxjn_result fyxjn_parse(const char* json_str);
fyxjn_result fyxjn_parse_n(const char* json, size_t len);
fyxjn_result fyxjn_parse_ex(const char* json, size_t len, const fyxjn_parse_options* opts);
fyxjn_value* fyxjn_parse_file(const char* path, const fyxjn_parse_options* opts, fyxjn_error* err);

void fyxjn_free_value(fyxjn_value* v);
void fyxjn_result_free(fyxjn_result* r);

/* Reads a whole file into a NUL-terminated buffer (caller frees). */
char* fyxjn_read_file(const char* path, size_t* out_len, fyxjn_error* err);

/* --- Builder API (heap values, freed with fyxjn_free_value) --- */

fyxjn_value* fyxjn_new_null(void);
fyxjn_value* fyxjn_new_bool(bool b);
fyxjn_value* fyxjn_new_number(double n);
fyxjn_value* fyxjn_new_string(const char* s);
fyxjn_value* fyxjn_new_stringn(const char* s, size_t len);
fyxjn_value* fyxjn_new_array(void);
fyxjn_value* fyxjn_new_object(void);

bool        fyxjn_array_push(fyxjn_value* arr, fyxjn_value* item);              /* Takes ownership */
bool        fyxjn_array_insert(fyxjn_value* arr, int index, fyxjn_value* item); /* Takes ownership */
fyxjn_value* fyxjn_array_get(const fyxjn_value* arr, int index);
fyxjn_value* fyxjn_array_detach(fyxjn_value* arr, int index);                   /* Caller owns result */
bool        fyxjn_array_remove(fyxjn_value* arr, int index);

bool        fyxjn_object_set(fyxjn_value* obj, const char* key, fyxjn_value* val); /* Replaces, takes ownership */
fyxjn_value* fyxjn_object_detach(fyxjn_value* obj, const char* key);               /* Caller owns result */
bool        fyxjn_object_remove(fyxjn_value* obj, const char* key);

/* Convenience setters (create the child value). */
bool fyxjn_object_set_string(fyxjn_value* obj, const char* key, const char* s);
bool fyxjn_object_set_number(fyxjn_value* obj, const char* key, double n);
bool fyxjn_object_set_bool(fyxjn_value* obj, const char* key, bool b);
bool fyxjn_object_set_null(fyxjn_value* obj, const char* key);

fyxjn_value* fyxjn_clone(const fyxjn_value* v);
bool        fyxjn_equals(const fyxjn_value* a, const fyxjn_value* b);
int         fyxjn_size(const fyxjn_value* v); /* Items, members, or string bytes */
const char* fyxjn_type_name(fyxjn_type type);

/* --- Iteration helpers ---
 *
 *   FYXJN_ARRAY_FOREACH(arr, item)  { ... item is the next fyxjn_value* ... }
 *   FYXJN_OBJECT_FOREACH(obj, pair) { ... pair->key, pair->value ... }
 *
 * Each expands to a single `for` statement, so `break` and `continue` work as
 * usual. NULL or a value of another type gives zero iterations. Do not add or
 * remove members of the container inside the loop body.
 */
#define FYXJN_ARRAY_FOREACH(arr, item)                                                             for (fyxjn_value **item##_it_ = ((arr) && (arr)->type == FYXJN_ARRAY) ? (arr)->as.array.items                                                                        : NULL,                                    **item##_end_ = item##_it_ ? item##_it_ + (arr)->as.array.count : NULL,                        *item = NULL;                                                                      item##_it_ < item##_end_ && ((item = *item##_it_), 1); item##_it_++)

#define FYXJN_OBJECT_FOREACH(obj, pair)                                                        for (fyxjn_pair* pair = ((obj) && (obj)->type == FYXJN_OBJECT) ? (obj)->as.object.pairs                                                                  : NULL;                           pair; pair = pair->next)

/* --- Getter API --- */

fyxjn_value* fyxjn_get_member(const fyxjn_value* obj, const char* key);
double      fyxjn_get_number(const fyxjn_value* obj, const char* key);
int64_t     fyxjn_get_int(const fyxjn_value* obj, const char* key);
const char* fyxjn_get_string(const fyxjn_value* obj, const char* key);
bool        fyxjn_get_bool(const fyxjn_value* obj, const char* key);

/* Dot-path access in one line: "user.address.city", "items[2].name". */
fyxjn_value* fyxjn_get_path(const fyxjn_value* root, const char* path);
const char* fyxjn_path_string(const fyxjn_value* root, const char* path, const char* fallback);
double      fyxjn_path_number(const fyxjn_value* root, const char* path, double fallback);
bool        fyxjn_path_bool(const fyxjn_value* root, const char* path, bool fallback);

/* --- Generator API --- */

typedef struct {
    int indent;         /* 0 = compact output, N = pretty-print with N spaces */
    bool sort_keys;     /* Canonical output with keys in byte order */
    bool escape_unicode;/* Escape non-ASCII characters as \uXXXX */
} fyxjn_serialize_options;

char* fyxjn_serialize(const fyxjn_value* v);                    /* Compact, caller frees */
char* fyxjn_serialize_pretty(const fyxjn_value* v, int indent); /* Pretty, caller frees */
char* fyxjn_serialize_ex(const fyxjn_value* v, const fyxjn_serialize_options* opts, size_t* out_len);

/* --- Encoding --- */

/* Strict UTF-8 check (RFC 3629: no overlongs, no surrogates, nothing above
 * U+10FFFF), SIMD-accelerated on ASCII runs. On failure, *bad_offset (when
 * not NULL) receives the offset of the first invalid byte. */
bool fyxjn_utf8_validate(const char* s, size_t len, size_t* bad_offset);

/* --- Arena allocator (memory pool, no fragmentation, O(1) release) --- */

fyxjn_arena* fyxjn_arena_create(size_t block_size);
void*       fyxjn_arena_alloc(fyxjn_arena* arena, size_t size);
char*       fyxjn_arena_strndup(fyxjn_arena* arena, const char* s, size_t len);
void        fyxjn_arena_reset(fyxjn_arena* arena);
size_t      fyxjn_arena_used(const fyxjn_arena* arena);
void        fyxjn_arena_destroy(fyxjn_arena* arena);

/* --- Library information --- */

const char* fyxjn_version(void);
const char* fyxjn_simd_backend(void); /* "sse2", "neon" or "scalar" */
const char* fyxjn_build_features(void);

#ifdef __cplusplus
}
#endif

#endif
