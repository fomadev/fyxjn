/*
 * The Guardian: a sanitizer that inspects raw network buffers before they
 * reach any parser. One pass, no allocation per value, constant memory.
 *
 * Rejects oversized payloads, invalid UTF-8, NUL bytes, deeply nested
 * structures ([[[[...]]]] JSON Denial-of-Service), huge strings, numbers or
 * containers, and malformed JSON. Used by the server middleware and by the
 * Safe-Gate reverse proxy mode.
 */
#ifndef FYXJN_GATE_H
#define FYXJN_GATE_H

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    size_t max_size;          /* Total bytes, 0 = unlimited */
    int max_depth;            /* 0 = FYXJN_DEFAULT_MAX_DEPTH */
    size_t max_string_length; /* Per string/number token, 0 = 64 KiB */
    size_t max_elements;      /* Per container, 0 = unlimited */
    bool require_object_root; /* Typical API bodies must be objects */
    bool allow_empty;         /* An empty body passes */
} fyxjn_gate_policy;

typedef struct {
    bool allowed;
    fyxjn_error error;
    const char* reason; /* Short machine-friendly reason, e.g. "depth_limit" */
    size_t body_offset; /* Payload start after an optional UTF-8 BOM */
} fyxjn_gate_verdict;

fyxjn_gate_policy fyxjn_gate_policy_default(void); /* 1 MiB, depth 64, 64 KiB strings, 10k elements */
fyxjn_gate_policy fyxjn_gate_policy_strict(void);  /* 64 KiB, depth 16, 4 KiB strings, 1k elements, object root */

bool fyxjn_gate_check(const char* buf, size_t len, const fyxjn_gate_policy* policy, fyxjn_gate_verdict* verdict);

#ifdef __cplusplus
}
#endif

#endif
