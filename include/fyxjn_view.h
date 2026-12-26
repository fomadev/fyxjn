/*
 * Zero-copy, non-destructive JSON view.
 *
 * The input buffer is validated and indexed into a flat token array whose
 * entries point back into the original bytes: no malloc() and no memcpy()
 * per string. Pass a caller-owned token array to parse with zero heap
 * allocations at all.
 */
#ifndef FYXJN_VIEW_H
#define FYXJN_VIEW_H

#include <stdint.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FYXJN_TOK_NONE = 0,
    FYXJN_TOK_OBJECT,
    FYXJN_TOK_ARRAY,
    FYXJN_TOK_STRING,
    FYXJN_TOK_NUMBER,
    FYXJN_TOK_TRUE,
    FYXJN_TOK_FALSE,
    FYXJN_TOK_NULL
} fyxjn_tok_type;

typedef struct {
    fyxjn_tok_type type;
    uint32_t start; /* Byte offset (strings: first byte after the opening quote) */
    uint32_t end;   /* Exclusive byte offset (strings: the closing quote) */
    uint32_t size;  /* Members (object) or items (array) */
    uint32_t next;  /* Index of the first token after this subtree */
    bool escaped;   /* String contains escape sequences */
} fyxjn_tok;

#define FYXJN_VIEW_NONE ((size_t)-1)

typedef struct {
    const char* json;
    size_t len;
    fyxjn_tok* tokens;
    size_t count;
    size_t capacity;
    bool owns_tokens;
    int max_depth;
} fyxjn_view;

/*
 * Indexes `json`. With tokens == NULL the token array is heap-allocated and
 * grows as needed (release with fyxjn_view_free). With a caller array the
 * parse fails with FYXJN_ERR_ELEMENT_LIMIT when it is too small.
 */
bool fyxjn_view_parse(fyxjn_view* view, const char* json, size_t len, fyxjn_tok* tokens, size_t capacity,
                     fyxjn_error* err);
void fyxjn_view_free(fyxjn_view* view);

size_t      fyxjn_view_find(const fyxjn_view* view, size_t object_tok, const char* key);
size_t      fyxjn_view_index(const fyxjn_view* view, size_t array_tok, size_t i);
size_t      fyxjn_view_path(const fyxjn_view* view, const char* path); /* "a.b[2].c" from the root */
bool        fyxjn_view_eq(const fyxjn_view* view, size_t tok, const char* s);
const char* fyxjn_view_raw(const fyxjn_view* view, size_t tok, size_t* len);
double      fyxjn_view_number(const fyxjn_view* view, size_t tok);
bool        fyxjn_view_bool(const fyxjn_view* view, size_t tok);
size_t      fyxjn_view_string(const fyxjn_view* view, size_t tok, char* out, size_t out_size); /* Decoded length */
fyxjn_value* fyxjn_view_to_value(const fyxjn_view* view, size_t tok); /* Materializes a subtree */

#ifdef __cplusplus
}
#endif

#endif
