/*
 * JSON Schema validation (practical subset of drafts 4 to 2020-12).
 *
 * Supported keywords: type, enum, const, $ref (local), allOf, anyOf, oneOf,
 * not, if/then/else, properties, required, additionalProperties,
 * minProperties, maxProperties, items, prefixItems, contains, minItems,
 * maxItems, uniqueItems, minimum, maximum, exclusiveMinimum,
 * exclusiveMaximum, multipleOf, minLength, maxLength and format
 * (email, uuid, ipv4, date, date-time). Unknown keywords are ignored.
 */
#ifndef FYXJN_SCHEMA_H
#define FYXJN_SCHEMA_H

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FYXJN_SCHEMA_MAX_ISSUES 32

typedef struct {
    char path[128];    /* Location in the instance, e.g. "$.user.age" */
    char keyword[24];  /* Failing keyword, e.g. "minimum" */
    char message[160];
} fyxjn_schema_issue;

typedef struct {
    int count;  /* Issues stored below */
    int total;  /* Issues found (may exceed FYXJN_SCHEMA_MAX_ISSUES) */
    fyxjn_schema_issue issues[FYXJN_SCHEMA_MAX_ISSUES];
} fyxjn_schema_report;

/* Returns true when `instance` matches `schema`. `report` may be NULL. */
bool fyxjn_schema_validate(const fyxjn_value* schema, const fyxjn_value* instance, fyxjn_schema_report* report);

/* Convenience: parse both documents then validate. */
bool fyxjn_schema_validate_json(const char* schema_json, const char* instance_json, fyxjn_schema_report* report,
                               fyxjn_error* err);

/* [{"path":..., "keyword":..., "message":...}, ...] */
fyxjn_value* fyxjn_schema_report_to_value(const fyxjn_schema_report* report);

#ifdef __cplusplus
}
#endif

#endif
