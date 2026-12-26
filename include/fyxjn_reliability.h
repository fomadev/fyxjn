/*
 * Fail-safe processing for critical systems (medical, industrial, automotive).
 *
 * - Shadow execution: parse the same input twice (on two threads when
 *   available) and compare the trees before trusting the result, so a
 *   bit-flip or a corrupted buffer is reported instead of propagated.
 * - Triple modular redundancy (TMR): keep three replicas of a document,
 *   read by majority vote and repair the corrupted replica in place.
 * - Structural checksums (FNV-1a 64) for integrity verification.
 */
#ifndef FYXJN_RELIABILITY_H
#define FYXJN_RELIABILITY_H

#include <stdint.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Order-sensitive structural checksum of a tree. */
uint64_t fyxjn_checksum(const fyxjn_value* v);

/* Parses twice and compares; fails with FYXJN_ERR_INTEGRITY on mismatch. */
fyxjn_result fyxjn_parse_verified(const char* json, size_t len, const fyxjn_parse_options* opts);

typedef struct {
    fyxjn_value* replica[3];
    uint64_t repairs; /* Replicas repaired so far */
} fyxjn_tmr;

fyxjn_tmr*         fyxjn_tmr_create(const fyxjn_value* v);
const fyxjn_value* fyxjn_tmr_read(fyxjn_tmr* tmr, bool* repaired); /* NULL when no majority exists */
bool              fyxjn_tmr_write(fyxjn_tmr* tmr, const fyxjn_value* v);
void              fyxjn_tmr_free(fyxjn_tmr* tmr);

#ifdef __cplusplus
}
#endif

#endif
