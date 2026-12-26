/*
 * Streaming SAX-style (event-driven) parser.
 *
 * Feed the input chunk by chunk; events fire as soon as tokens complete.
 * Memory use is constant and decided at creation time (depth stack + one
 * token buffer), whatever the size of the stream: ideal for multi-GB files,
 * sockets and endless IoT sensor feeds (NDJSON with multi_document).
 */
#ifndef FYXJN_SAX_H
#define FYXJN_SAX_H

#include <stdint.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Every callback is optional. Return false to abort parsing. */
typedef struct {
    bool (*on_object_start)(void* user);
    bool (*on_object_end)(void* user);
    bool (*on_array_start)(void* user);
    bool (*on_array_end)(void* user);
    bool (*on_key)(void* user, const char* key, size_t len);
    bool (*on_string)(void* user, const char* s, size_t len);
    bool (*on_number)(void* user, double value, const char* raw, size_t len);
    bool (*on_bool)(void* user, bool value);
    bool (*on_null)(void* user);
    bool (*on_document_end)(void* user);
} fyxjn_sax_handler;

typedef struct {
    int max_depth;         /* 0 = FYXJN_DEFAULT_MAX_DEPTH */
    size_t max_token_size; /* Longest string/number in bytes, 0 = 64 KiB */
    size_t max_elements;   /* Items per container, 0 = unlimited */
    bool multi_document;   /* Accept a stream of values (NDJSON, concatenated JSON) */
} fyxjn_sax_options;

typedef struct fyxjn_sax fyxjn_sax;

fyxjn_sax*         fyxjn_sax_create(const fyxjn_sax_handler* handler, void* user, const fyxjn_sax_options* opts);
bool              fyxjn_sax_feed(fyxjn_sax* sax, const char* data, size_t len);
bool              fyxjn_sax_finish(fyxjn_sax* sax);
const fyxjn_error* fyxjn_sax_error(const fyxjn_sax* sax);
size_t            fyxjn_sax_memory(const fyxjn_sax* sax);    /* Constant footprint in bytes */
uint64_t          fyxjn_sax_bytes(const fyxjn_sax* sax);     /* Bytes consumed so far */
uint64_t          fyxjn_sax_documents(const fyxjn_sax* sax); /* Completed top-level values */
void              fyxjn_sax_reset(fyxjn_sax* sax);
void              fyxjn_sax_destroy(fyxjn_sax* sax);

/* One-shot structural validation without building a tree. */
bool fyxjn_sax_validate(const char* data, size_t len, const fyxjn_sax_options* opts, fyxjn_error* err);

#ifdef __cplusplus
}
#endif

#endif
