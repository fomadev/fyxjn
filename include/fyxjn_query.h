/*
 * FyxQuery - JSONPath queries evaluated natively on FyxJn trees.
 *
 *   $.store.book[0].title          child and index access
 *   $.store.book[-1]               negative index (from the end)
 *   $.store.book[0:2], [::-1]      slices with optional step
 *   $.store.*, $.store.book[*]     wildcards
 *   $..price                       recursive descent
 *   $['store']['book'], [0,2]      bracket notation and unions
 *   $..book[?(@.price < 10)]       filters: == != < <= > >=, &&, ||, !,
 *   $..book[?(@.isbn)]             existence tests, ( ) grouping and $-paths
 */
#ifndef FYXJN_QUERY_H
#define FYXJN_QUERY_H

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fyxjn_compiled_query fyxjn_compiled_query;

/* Return false to stop the iteration. */
typedef bool (*fyxjn_query_fn)(const fyxjn_value* match, void* user);

fyxjn_compiled_query* fyxjn_query_compile(const char* path, fyxjn_error* err);
int                  fyxjn_query_exec(const fyxjn_compiled_query* q, const fyxjn_value* root, fyxjn_query_fn fn, void* user);
void                 fyxjn_query_free(fyxjn_compiled_query* q);

/* One-shot helpers. fyxjn_query returns a new array of copies (NULL on error). */
fyxjn_value*       fyxjn_query(const fyxjn_value* root, const char* path, fyxjn_error* err);
const fyxjn_value* fyxjn_query_first(const fyxjn_value* root, const char* path, fyxjn_error* err);
int               fyxjn_query_count(const fyxjn_value* root, const char* path, fyxjn_error* err);

#ifdef __cplusplus
}
#endif

#endif
