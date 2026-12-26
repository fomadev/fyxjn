/*
 * JSON <-> C struct mapping (reflection-style binding).
 *
 *   typedef struct { int id; char* name; double score; bool active; } User;
 *   static const fyxjn_field user_fields[] = {
 *       FYXJN_FIELD_INT(User, id, "id", true),
 *       FYXJN_FIELD_STRING(User, name, "name", true),
 *       FYXJN_FIELD_DOUBLE(User, score, "score", false),
 *       FYXJN_FIELD_BOOL(User, active, "active", false),
 *   };
 *   User u = {0};
 *   fyxjn_map_parse(json, user_fields, FYXJN_FIELDS_COUNT(user_fields), &u, &err);
 */
#ifndef FYXJN_MAP_H
#define FYXJN_MAP_H

#include <stddef.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FYXJN_MAP_INT,    /* int */
    FYXJN_MAP_INT64,  /* int64_t */
    FYXJN_MAP_DOUBLE, /* double */
    FYXJN_MAP_FLOAT,  /* float */
    FYXJN_MAP_BOOL,   /* bool */
    FYXJN_MAP_STRING, /* char* (heap copy, released by fyxjn_map_free) */
    FYXJN_MAP_STRBUF, /* char[N] fixed buffer (truncation is an error) */
    FYXJN_MAP_OBJECT, /* Nested struct described by a sub-field table */
    FYXJN_MAP_VALUE   /* fyxjn_value* deep copy (arrays, free-form data) */
} fyxjn_map_type;

typedef struct fyxjn_field {
    const char* key;
    fyxjn_map_type type;
    size_t offset;
    size_t size;
    bool required;
    const struct fyxjn_field* fields; /* FYXJN_MAP_OBJECT only */
    size_t field_count;
} fyxjn_field;

#define FYXJN_FIELDS_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))
#define FYXJN_FIELD_(T, m, key, kind, req) {key, kind, offsetof(T, m), sizeof(((T*)0)->m), req, NULL, 0}

#define FYXJN_FIELD_INT(T, m, key, req)    FYXJN_FIELD_(T, m, key, FYXJN_MAP_INT, req)
#define FYXJN_FIELD_INT64(T, m, key, req)  FYXJN_FIELD_(T, m, key, FYXJN_MAP_INT64, req)
#define FYXJN_FIELD_DOUBLE(T, m, key, req) FYXJN_FIELD_(T, m, key, FYXJN_MAP_DOUBLE, req)
#define FYXJN_FIELD_FLOAT(T, m, key, req)  FYXJN_FIELD_(T, m, key, FYXJN_MAP_FLOAT, req)
#define FYXJN_FIELD_BOOL(T, m, key, req)   FYXJN_FIELD_(T, m, key, FYXJN_MAP_BOOL, req)
#define FYXJN_FIELD_STRING(T, m, key, req) FYXJN_FIELD_(T, m, key, FYXJN_MAP_STRING, req)
#define FYXJN_FIELD_STRBUF(T, m, key, req) FYXJN_FIELD_(T, m, key, FYXJN_MAP_STRBUF, req)
#define FYXJN_FIELD_VALUE(T, m, key, req)  FYXJN_FIELD_(T, m, key, FYXJN_MAP_VALUE, req)
#define FYXJN_FIELD_OBJECT(T, m, key, req, sub) \
    {key, FYXJN_MAP_OBJECT, offsetof(T, m), sizeof(((T*)0)->m), req, sub, FYXJN_FIELDS_COUNT(sub)}

/* Fills `out` from a JSON object. On failure err names the faulty field path. */
bool fyxjn_map_to_struct(const fyxjn_value* obj, const fyxjn_field* fields, size_t count, void* out,
                        fyxjn_error* err);

/* Parses `json` and maps it in one call. */
bool fyxjn_map_parse(const char* json, const fyxjn_field* fields, size_t count, void* out, fyxjn_error* err);

/* Builds a JSON object from a struct (inverse mapping). */
fyxjn_value* fyxjn_struct_to_value(const void* in, const fyxjn_field* fields, size_t count);
char*       fyxjn_struct_to_json(const void* in, const fyxjn_field* fields, size_t count, int indent);

/* Releases heap members (FYXJN_MAP_STRING / FYXJN_MAP_VALUE) of a mapped struct. */
void fyxjn_map_free(void* s, const fyxjn_field* fields, size_t count);

/*
 * Code generator ("the Unifier"): emits C struct declarations and their
 * field tables from a sample JSON document. Caller frees the returned code.
 */
char* fyxjn_generate_struct(const fyxjn_value* sample, const char* type_name);

#ifdef __cplusplus
}
#endif

#endif
