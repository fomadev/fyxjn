/*
 * libFuzzer / AFL++ harnesses for the FyxJn core (no network code involved).
 *
 * One source, one target per build: compile with -DFYXJN_FUZZ_<TARGET>, where
 * TARGET is PARSE, REPAIR, SAX, QUERY, PATCH, SCHEMA, MSGPACK or UTF8.
 *
 *   make fuzz                      libFuzzer binaries in build/fuzz (needs clang)
 *   make fuzz-run FUZZ_TIME=60     run every target for 60 s on its seed corpus
 *   make fuzz-replay               replay the corpus with any compiler (CI, sanitizers)
 *
 * Inputs that carry two documents (query, patch, schema) are split at the
 * first newline: "<first>\n<second>".
 */
#include "../../include/fyxjn.h"
#include "../../include/fyxjn_msgpack.h"
#include "../../include/fyxjn_patch.h"
#include "../../include/fyxjn_query.h"
#include "../../include/fyxjn_repair.h"
#include "../../include/fyxjn_sax.h"
#include "../../include/fyxjn_schema.h"
#include "../../include/fyxjn_view.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FUZZ_MAX_INPUT (256u * 1024u)

/* Aborts with a message: libFuzzer and the replay driver both report it as a crash. */
#define FUZZ_ASSERT(cond)                                                          \
    do {                                                                           \
        if (!(cond)) {                                                             \
            fprintf(stderr, "fuzz invariant failed: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            abort();                                                               \
        }                                                                          \
    } while (0)

/* NUL-terminated copy of the input (most APIs take C strings too). */
static inline char* dup_input(const uint8_t* data, size_t size) {
    char* s = malloc(size + 1);
    if (!s) return NULL;
    if (size) memcpy(s, data, size);
    s[size] = '\0';
    return s;
}

/* Splits "<a>\n<b>" in place; returns b (or NULL when there is no newline). */
static inline char* split_input(char* s, size_t size, size_t* a_len, size_t* b_len) {
    char* nl = memchr(s, '\n', size);
    if (!nl) return NULL;
    *nl = '\0';
    *a_len = (size_t)(nl - s);
    *b_len = size - *a_len - 1;
    return nl + 1;
}

/* Duplicate keys are rejected so that equality-based invariants stay meaningful. */
static inline fyxjn_value* parse_part(const char* s, size_t len) {
    fyxjn_parse_options o = fyxjn_parse_options_default();
    o.flags = FYXJN_PARSE_REJECT_DUPLICATE_KEYS;
    fyxjn_result r = fyxjn_parse_ex(s, len, &o);
    return r.is_valid ? r.root : NULL;
}

/* Non-finite numbers break equality-based invariants: 1e400 parses to infinity,
 * which JSON serializes as null, and NaN (possible in MessagePack) is never equal
 * to itself. */
static inline bool all_finite(const fyxjn_value* v) {
    if (v->type == FYXJN_NUMBER) return v->as.number - v->as.number == 0;
    if (v->type == FYXJN_ARRAY) {
        FYXJN_ARRAY_FOREACH(v, item) if (!all_finite(item)) return false;
    } else if (v->type == FYXJN_OBJECT) {
        FYXJN_OBJECT_FOREACH(v, pair) if (!all_finite(pair->value)) return false;
    }
    return true;
}

#if defined(FYXJN_FUZZ_PARSE)
static void fuzz_one(const uint8_t* data, size_t size) {
    fyxjn_parse_options o = fyxjn_parse_options_default();
    unsigned mode = (size && (data[0] & 1)) ? FYXJN_PARSE_RELAXED : 0;
    o.flags = mode | FYXJN_PARSE_REJECT_DUPLICATE_KEYS;
    fyxjn_result r = fyxjn_parse_ex((const char*)data, size, &o);
    if (r.is_valid) {
        /* Invariant: whatever parses serializes, and the output parses back to an equal tree. */
        fyxjn_serialize_options so = {size & 2 ? 2 : 0, (size & 4) != 0, (size & 8) != 0};
        size_t n = 0;
        char* text = fyxjn_serialize_ex(r.root, &so, &n);
        FUZZ_ASSERT(text != NULL);
        fyxjn_result back = fyxjn_parse_n(text, n);
        FUZZ_ASSERT(back.is_valid);
        if (all_finite(r.root)) FUZZ_ASSERT(fyxjn_equals(r.root, back.root));
        fyxjn_free_value(back.root);
        free(text);
        /* The zero-copy view and the streaming parser agree on validity (strict mode). */
        if (mode == 0) {
            fyxjn_view view;
            fyxjn_error err;
            memset(&view, 0, sizeof(view));
            FUZZ_ASSERT(fyxjn_view_parse(&view, (const char*)data, size, NULL, 0, &err));
            fyxjn_view_free(&view);
        }
    } else {
        FUZZ_ASSERT(r.root == NULL && r.error.code != FYXJN_OK);
    }
    fyxjn_free_value(r.root);

    /* Arena allocation path. */
    fyxjn_arena* arena = fyxjn_arena_create(4096);
    if (arena) {
        o.arena = arena;
        o.flags = mode; /* Duplicate keys allowed on this path */
        fyxjn_result a = fyxjn_parse_ex((const char*)data, size, &o);
        (void)a;
        fyxjn_arena_destroy(arena);
    }
}

#elif defined(FYXJN_FUZZ_REPAIR)
static void fuzz_one(const uint8_t* data, size_t size) {
    fyxjn_repair_report rep;
    size_t n = 0;
    char* fixed = fyxjn_repair((const char*)data, size, &n, &rep);
    free(fixed);
    fyxjn_result r = fyxjn_parse_lenient((const char*)data, size, &rep);
    fyxjn_free_value(r.root);
}

#elif defined(FYXJN_FUZZ_SAX)
static bool on_any(void* u) { (*(uint64_t*)u)++; return true; }
static bool on_str(void* u, const char* s, size_t n) { (void)s; (void)n; (*(uint64_t*)u)++; return true; }
static bool on_num(void* u, double v, const char* raw, size_t n) { (void)v; (void)raw; (void)n; (*(uint64_t*)u)++; return true; }
static bool on_bool(void* u, bool b) { (void)b; (*(uint64_t*)u)++; return true; }

static void fuzz_one(const uint8_t* data, size_t size) {
    fyxjn_sax_handler h = {on_any, on_any, on_any, on_any, on_str, on_str, on_num, on_bool, on_any, on_any};
    fyxjn_sax_options o;
    memset(&o, 0, sizeof(o));
    o.multi_document = size && (data[0] & 1);
    o.max_token_size = 4096;
    uint64_t events = 0;
    fyxjn_sax* sax = fyxjn_sax_create(&h, &events, &o);
    if (!sax) return;
    /* Feed in irregular chunks to exercise the cross-chunk token buffers. */
    size_t pos = 0, step = 1;
    bool ok = true;
    while (ok && pos < size) {
        size_t n = size - pos < step ? size - pos : step;
        ok = fyxjn_sax_feed(sax, (const char*)data + pos, n);
        pos += n;
        step = step * 3 % 61 + 1;
    }
    if (ok) fyxjn_sax_finish(sax);
    fyxjn_sax_destroy(sax);

    fyxjn_error err;
    bool streamed = fyxjn_sax_validate((const char*)data, size, NULL, &err);
    fyxjn_result r = fyxjn_parse_n((const char*)data, size);
    /* Invariant: one-shot DOM parsing and streaming validation agree. Both
     * apply the default limits, except the 64 KiB SAX token limit. */
    if (size < 65536) FUZZ_ASSERT(streamed == r.is_valid);
    fyxjn_free_value(r.root);
}

#elif defined(FYXJN_FUZZ_QUERY)
static void fuzz_one(const uint8_t* data, size_t size) {
    char* s = dup_input(data, size);
    if (!s) return;
    size_t plen, dlen;
    char* doc_text = split_input(s, size, &plen, &dlen);
    if (doc_text) {
        fyxjn_value* doc = parse_part(doc_text, dlen);
        fyxjn_error err;
        fyxjn_value* out = fyxjn_query(doc, s, &err);
        fyxjn_free_value(out);
        fyxjn_value* first = fyxjn_get_path(doc, s);
        (void)first;
        fyxjn_free_value(doc);
    }
    free(s);
}

#elif defined(FYXJN_FUZZ_PATCH)
static void fuzz_one(const uint8_t* data, size_t size) {
    char* s = dup_input(data, size);
    if (!s) return;
    size_t alen, blen;
    char* b = split_input(s, size, &alen, &blen);
    if (b) {
        fyxjn_value* doc = parse_part(s, alen);
        fyxjn_value* patch = parse_part(b, blen);
        if (doc && patch) {
            fyxjn_value* original = fyxjn_clone(doc);
            /* Invariant: diff(a, b) applied to a gives b. */
            fyxjn_value* d = fyxjn_diff(doc, patch);
            fyxjn_value* work = fyxjn_clone(doc);
            fyxjn_error err;
            if (d && work) {
                FUZZ_ASSERT(fyxjn_patch_apply(&work, d, &err));
                FUZZ_ASSERT(fyxjn_equals(work, patch));
            }
            fyxjn_free_value(work);
            fyxjn_free_value(d);
            /* Arbitrary JSON Patch / Merge Patch documents never crash. */
            fyxjn_patch_apply(&doc, patch, &err);
            fyxjn_value* merged = fyxjn_merge_patch(original, patch);
            fyxjn_free_value(merged);
            fyxjn_value* pointed = fyxjn_pointer_get(patch, s);
            (void)pointed;
        }
        fyxjn_free_value(doc);
        fyxjn_free_value(patch);
    }
    free(s);
}

#elif defined(FYXJN_FUZZ_SCHEMA)
static void fuzz_one(const uint8_t* data, size_t size) {
    char* s = dup_input(data, size);
    if (!s) return;
    size_t alen, blen;
    char* b = split_input(s, size, &alen, &blen);
    if (b) {
        fyxjn_value* schema = parse_part(s, alen);
        fyxjn_value* inst = parse_part(b, blen);
        if (schema && inst) {
            fyxjn_schema_report rep;
            memset(&rep, 0, sizeof(rep));
            fyxjn_schema_validate(schema, inst, &rep);
            FUZZ_ASSERT(rep.count >= 0 && rep.count <= FYXJN_SCHEMA_MAX_ISSUES && rep.count <= rep.total);
        }
        fyxjn_free_value(schema);
        fyxjn_free_value(inst);
    }
    free(s);
}

#elif defined(FYXJN_FUZZ_MSGPACK)
static void fuzz_one(const uint8_t* data, size_t size) {
    fyxjn_error err;
    fyxjn_value* v = fyxjn_msgpack_decode(data, size, &err);
    if (v) {
        /* Invariant: decode -> encode -> decode is stable. */
        size_t n = 0;
        uint8_t* enc = fyxjn_msgpack_encode(v, &n);
        FUZZ_ASSERT(enc != NULL);
        fyxjn_value* again = fyxjn_msgpack_decode(enc, n, &err);
        FUZZ_ASSERT(again != NULL);
        if (all_finite(v)) FUZZ_ASSERT(fyxjn_equals(v, again));
        fyxjn_free_value(again);
        free(enc);
    }
    fyxjn_free_value(v);
    char* json = fyxjn_msgpack_to_json(data, size, &err);
    free(json);
}

#elif defined(FYXJN_FUZZ_UTF8)
/* Byte-at-a-time reference decoder (RFC 3629), compared with the SIMD validator. */
static size_t reference_invalid_at(const uint8_t* s, size_t n) {
    size_t i = 0;
    while (i < n) {
        uint32_t c = s[i], cp, min;
        size_t len;
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; min = 0x80; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; min = 0x800; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; min = 0x10000; }
        else return i;
        if (i + len > n) return i;
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xC0) != 0x80) return i;
            cp = (cp << 6) | (s[i + k] & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return i;
        i += len;
    }
    return n;
}

static void fuzz_one(const uint8_t* data, size_t size) {
    size_t bad = 0;
    bool ok = fyxjn_utf8_validate((const char*)data, size, &bad);
    size_t ref = reference_invalid_at(data, size);
    FUZZ_ASSERT(ok == (ref == size));
    if (!ok) FUZZ_ASSERT(bad == ref);
}

#else
#error "define one FYXJN_FUZZ_<TARGET> macro"
#endif

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size > FUZZ_MAX_INPUT) return 0;
    fuzz_one(data, size);
    return 0;
}
