/*
 * Differential state tracking: JSON Pointer (RFC 6901), JSON Patch
 * (RFC 6902) and JSON Merge Patch (RFC 7396).
 *
 * Instead of resending a whole document, compute the delta between the
 * previous and the current state and ship only that.
 */
#ifndef FYXJN_PATCH_H
#define FYXJN_PATCH_H

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* "/store/books/0/title" -> borrowed pointer, NULL when absent. "" is the root. */
fyxjn_value* fyxjn_pointer_get(const fyxjn_value* root, const char* pointer);

/* RFC 6902: returns an array of operations turning `from` into `to`. */
fyxjn_value* fyxjn_diff(const fyxjn_value* from, const fyxjn_value* to);

/*
 * Applies an RFC 6902 patch atomically: on failure *doc is left untouched.
 * Supports add, remove, replace, move, copy and test.
 */
bool fyxjn_patch_apply(fyxjn_value** doc, const fyxjn_value* patch, fyxjn_error* err);

/* RFC 7396: consumes `target`, returns the merged document. */
fyxjn_value* fyxjn_merge_patch(fyxjn_value* target, const fyxjn_value* patch);

/* Smallest merge patch turning `from` into `to` (null marks deletions). */
fyxjn_value* fyxjn_merge_diff(const fyxjn_value* from, const fyxjn_value* to);

#ifdef __cplusplus
}
#endif

#endif
