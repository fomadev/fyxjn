#include "../../include/fyxjn_map.h"
#include "../common/buf.h"
#include "../core/internal.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* --- JSON -> struct --- */

static bool map_fields(const fyxjn_value* obj, const fyxjn_field* fields, size_t count, unsigned char* base,
                       const char* prefix, fyxjn_error* err);

static bool is_integral(double d) {
    return d > -9.2e18 && d < 9.2e18 && d == (double)(long long)d;
}

static bool map_one(const fyxjn_value* v, const fyxjn_field* f, unsigned char* dst, const char* path, fyxjn_error* err) {
    switch (f->type) {
        case FYXJN_MAP_INT:
        case FYXJN_MAP_INT64: {
            if (v->type != FYXJN_NUMBER || !is_integral(v->as.number)) {
                fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: expected an integer, got %s", path, fyxjn_type_name(v->type));
                return false;
            }
            double d = v->as.number;
            if (f->type == FYXJN_MAP_INT) {
                if (d < INT_MIN || d > INT_MAX) {
                    fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: integer out of range", path);
                    return false;
                }
                int x = (int)d;
                memcpy(dst, &x, sizeof(x));
            } else {
                int64_t x = (int64_t)d;
                memcpy(dst, &x, sizeof(x));
            }
            return true;
        }
        case FYXJN_MAP_DOUBLE:
        case FYXJN_MAP_FLOAT:
            if (v->type != FYXJN_NUMBER) {
                fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: expected a number, got %s", path, fyxjn_type_name(v->type));
                return false;
            }
            if (f->type == FYXJN_MAP_DOUBLE) memcpy(dst, &v->as.number, sizeof(double));
            else { float x = (float)v->as.number; memcpy(dst, &x, sizeof(x)); }
            return true;
        case FYXJN_MAP_BOOL:
            if (v->type != FYXJN_BOOL) {
                fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: expected a boolean, got %s", path, fyxjn_type_name(v->type));
                return false;
            }
            memcpy(dst, &v->as.boolean, sizeof(bool));
            return true;
        case FYXJN_MAP_STRING: {
            if (v->type != FYXJN_STRING) {
                fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: expected a string, got %s", path, fyxjn_type_name(v->type));
                return false;
            }
            char* old;
            memcpy(&old, dst, sizeof(char*));
            free(old);
            char* s = fyxjn_strdup(v->as.string);
            if (!s) { fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL); return false; }
            memcpy(dst, &s, sizeof(char*));
            return true;
        }
        case FYXJN_MAP_STRBUF: {
            if (v->type != FYXJN_STRING) {
                fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: expected a string, got %s", path, fyxjn_type_name(v->type));
                return false;
            }
            size_t n = strlen(v->as.string);
            if (n + 1 > f->size) {
                fyxjn_error_set(err, FYXJN_ERR_STRING_LIMIT, "%s: string of %zu bytes does not fit in %zu bytes", path, n, f->size - 1);
                return false;
            }
            memcpy(dst, v->as.string, n + 1);
            return true;
        }
        case FYXJN_MAP_OBJECT:
            if (v->type != FYXJN_OBJECT) {
                fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "%s: expected an object, got %s", path, fyxjn_type_name(v->type));
                return false;
            }
            return map_fields(v, f->fields, f->field_count, dst, path, err);
        case FYXJN_MAP_VALUE: {
            fyxjn_value* old;
            memcpy(&old, dst, sizeof(old));
            fyxjn_free_value(old);
            fyxjn_value* c = fyxjn_clone(v);
            if (!c) { fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL); return false; }
            memcpy(dst, &c, sizeof(c));
            return true;
        }
    }
    fyxjn_error_set(err, FYXJN_ERR_INVALID_ARGUMENT, "%s: unknown field type", path);
    return false;
}

static bool map_fields(const fyxjn_value* obj, const fyxjn_field* fields, size_t count, unsigned char* base,
                       const char* prefix, fyxjn_error* err) {
    for (size_t i = 0; i < count; i++) {
        const fyxjn_field* f = &fields[i];
        char path[192];
        if (prefix && *prefix) snprintf(path, sizeof(path), "%s.%s", prefix, f->key);
        else snprintf(path, sizeof(path), "%s", f->key);
        const fyxjn_value* v = fyxjn_get_member(obj, f->key);
        if (!v || (v->type == FYXJN_NULL && f->type != FYXJN_MAP_VALUE)) {
            if (f->required) {
                fyxjn_error_set(err, FYXJN_ERR_MISSING_FIELD, "%s: required field is missing", path);
                return false;
            }
            continue;
        }
        if (!map_one(v, f, base + f->offset, path, err)) return false;
    }
    return true;
}

bool fyxjn_map_to_struct(const fyxjn_value* obj, const fyxjn_field* fields, size_t count, void* out, fyxjn_error* err) {
    fyxjn_error_clear(err);
    if (!obj || !fields || !out) { fyxjn_error_set(err, FYXJN_ERR_NULL_INPUT, NULL); return false; }
    if (obj->type != FYXJN_OBJECT) {
        fyxjn_error_set(err, FYXJN_ERR_TYPE_MISMATCH, "root: expected an object, got %s", fyxjn_type_name(obj->type));
        return false;
    }
    return map_fields(obj, fields, count, out, "", err);
}

bool fyxjn_map_parse(const char* json, const fyxjn_field* fields, size_t count, void* out, fyxjn_error* err) {
    fyxjn_result r = fyxjn_parse(json);
    if (!r.is_valid) {
        if (err) *err = r.error;
        return false;
    }
    bool ok = fyxjn_map_to_struct(r.root, fields, count, out, err);
    fyxjn_free_value(r.root);
    return ok;
}

/* --- struct -> JSON --- */

fyxjn_value* fyxjn_struct_to_value(const void* in, const fyxjn_field* fields, size_t count) {
    if (!in || !fields) return NULL;
    const unsigned char* base = in;
    fyxjn_value* obj = fyxjn_new_object();
    if (!obj) return NULL;
    for (size_t i = 0; i < count; i++) {
        const fyxjn_field* f = &fields[i];
        const unsigned char* src = base + f->offset;
        fyxjn_value* v = NULL;
        switch (f->type) {
            case FYXJN_MAP_INT: { int x; memcpy(&x, src, sizeof(x)); v = fyxjn_new_number(x); break; }
            case FYXJN_MAP_INT64: { int64_t x; memcpy(&x, src, sizeof(x)); v = fyxjn_new_number((double)x); break; }
            case FYXJN_MAP_DOUBLE: { double x; memcpy(&x, src, sizeof(x)); v = fyxjn_new_number(x); break; }
            case FYXJN_MAP_FLOAT: { float x; memcpy(&x, src, sizeof(x)); v = fyxjn_new_number(x); break; }
            case FYXJN_MAP_BOOL: { bool x; memcpy(&x, src, sizeof(x)); v = fyxjn_new_bool(x); break; }
            case FYXJN_MAP_STRING: {
                char* s;
                memcpy(&s, src, sizeof(s));
                v = s ? fyxjn_new_string(s) : fyxjn_new_null();
                break;
            }
            case FYXJN_MAP_STRBUF: v = fyxjn_new_stringn((const char*)src, strnlen((const char*)src, f->size)); break;
            case FYXJN_MAP_OBJECT: v = fyxjn_struct_to_value(src, f->fields, f->field_count); break;
            case FYXJN_MAP_VALUE: {
                fyxjn_value* x;
                memcpy(&x, src, sizeof(x));
                v = x ? fyxjn_clone(x) : fyxjn_new_null();
                break;
            }
        }
        if (!v || !fyxjn_object_set(obj, f->key, v)) {
            fyxjn_free_value(v);
            fyxjn_free_value(obj);
            return NULL;
        }
    }
    return obj;
}

char* fyxjn_struct_to_json(const void* in, const fyxjn_field* fields, size_t count, int indent) {
    fyxjn_value* v = fyxjn_struct_to_value(in, fields, count);
    if (!v) return NULL;
    char* out = indent > 0 ? fyxjn_serialize_pretty(v, indent) : fyxjn_serialize(v);
    fyxjn_free_value(v);
    return out;
}

void fyxjn_map_free(void* s, const fyxjn_field* fields, size_t count) {
    if (!s || !fields) return;
    unsigned char* base = s;
    for (size_t i = 0; i < count; i++) {
        const fyxjn_field* f = &fields[i];
        unsigned char* p = base + f->offset;
        if (f->type == FYXJN_MAP_STRING) {
            char* str;
            memcpy(&str, p, sizeof(str));
            free(str);
            str = NULL;
            memcpy(p, &str, sizeof(str));
        } else if (f->type == FYXJN_MAP_VALUE) {
            fyxjn_value* v;
            memcpy(&v, p, sizeof(v));
            fyxjn_free_value(v);
            v = NULL;
            memcpy(p, &v, sizeof(v));
        } else if (f->type == FYXJN_MAP_OBJECT) {
            fyxjn_map_free(p, f->fields, f->field_count);
        }
    }
}

/* --- Code generator ("the Unifier") --- */

static void c_identifier(const char* key, char* out, size_t n) {
    size_t k = 0;
    if (!isalpha((unsigned char)key[0]) && key[0] != '_' && k + 1 < n) out[k++] = '_';
    for (const char* p = key; *p && k + 1 < n; p++)
        out[k++] = (isalnum((unsigned char)*p) || *p == '_') ? *p : '_';
    out[k] = '\0';
    static const char* reserved[] = {"int", "char", "float", "double", "long", "short", "signed", "unsigned",
                                     "void", "struct", "union", "enum", "if", "else", "for", "while", "do",
                                     "switch", "case", "default", "return", "break", "continue", "goto",
                                     "static", "const", "volatile", "extern", "auto", "register", "sizeof",
                                     "typedef", "bool", "inline", "restrict"};
    for (size_t i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++) {
        if (strcmp(out, reserved[i]) == 0 && k + 2 < n) { out[k++] = '_'; out[k] = '\0'; break; }
    }
}

static void type_name_for(const char* parent, const char* key, char* out, size_t n) {
    char id[96];
    c_identifier(key, id, sizeof(id));
    if (id[0] >= 'a' && id[0] <= 'z') id[0] = (char)(id[0] - 32);
    snprintf(out, n, "%s%s", parent, id);
}

static void gen_struct(fyxjn_buf* decls, fyxjn_buf* tables, const fyxjn_value* obj, const char* name) {
    /* Nested objects first so their types are declared before use. */
    for (fyxjn_pair* p = obj->as.object.pairs; p; p = p->next) {
        if (p->value->type == FYXJN_OBJECT) {
            char sub[160];
            type_name_for(name, p->key, sub, sizeof(sub));
            gen_struct(decls, tables, p->value, sub);
        }
    }
    fyxjn_buf_printf(decls, "typedef struct {\n");
    for (fyxjn_pair* p = obj->as.object.pairs; p; p = p->next) {
        char id[96];
        c_identifier(p->key, id, sizeof(id));
        const fyxjn_value* v = p->value;
        switch (v->type) {
            case FYXJN_BOOL: fyxjn_buf_printf(decls, "    bool %s;\n", id); break;
            case FYXJN_NUMBER:
                if (is_integral(v->as.number) && v->as.number >= INT_MIN && v->as.number <= INT_MAX)
                    fyxjn_buf_printf(decls, "    int %s;\n", id);
                else if (is_integral(v->as.number))
                    fyxjn_buf_printf(decls, "    int64_t %s;\n", id);
                else
                    fyxjn_buf_printf(decls, "    double %s;\n", id);
                break;
            case FYXJN_STRING: fyxjn_buf_printf(decls, "    char* %s;\n", id); break;
            case FYXJN_OBJECT: {
                char sub[160];
                type_name_for(name, p->key, sub, sizeof(sub));
                fyxjn_buf_printf(decls, "    %s %s;\n", sub, id);
                break;
            }
            default: fyxjn_buf_printf(decls, "    fyxjn_value* %s; /* %s */\n", id, fyxjn_type_name(v->type)); break;
        }
    }
    fyxjn_buf_printf(decls, "} %s;\n\n", name);

    fyxjn_buf_printf(tables, "static const fyxjn_field %s_fields[] = {\n", name);
    for (fyxjn_pair* p = obj->as.object.pairs; p; p = p->next) {
        char id[96];
        c_identifier(p->key, id, sizeof(id));
        const fyxjn_value* v = p->value;
        const char* macro = "VALUE";
        switch (v->type) {
            case FYXJN_BOOL: macro = "BOOL"; break;
            case FYXJN_NUMBER:
                macro = !is_integral(v->as.number) ? "DOUBLE"
                        : (v->as.number >= INT_MIN && v->as.number <= INT_MAX) ? "INT" : "INT64";
                break;
            case FYXJN_STRING: macro = "STRING"; break;
            case FYXJN_OBJECT: macro = "OBJECT"; break;
            default: break;
        }
        fyxjn_buf_printf(tables, "    FYXJN_FIELD_%s(%s, %s, ", macro, name, id);
        fyxjn_buf_json_string(tables, p->key, false);
        if (v->type == FYXJN_OBJECT) {
            char sub[160];
            type_name_for(name, p->key, sub, sizeof(sub));
            fyxjn_buf_printf(tables, ", true, %s_fields),\n", sub);
        } else {
            fyxjn_buf_printf(tables, ", true),\n");
        }
    }
    fyxjn_buf_printf(tables, "};\n\n");
}

char* fyxjn_generate_struct(const fyxjn_value* sample, const char* type_name) {
    if (!sample) return NULL;
    const fyxjn_value* obj = sample;
    if (obj->type == FYXJN_ARRAY && obj->as.array.count > 0) obj = obj->as.array.items[0];
    if (obj->type != FYXJN_OBJECT) return NULL;
    char name[96];
    c_identifier(type_name && *type_name ? type_name : "Document", name, sizeof(name));
    fyxjn_buf decls, tables, out;
    fyxjn_buf_init(&decls, 512);
    fyxjn_buf_init(&tables, 512);
    fyxjn_buf_init(&out, 1024);
    gen_struct(&decls, &tables, obj, name);
    fyxjn_buf_printf(&out, "/* Generated by FyxJn %s (fyxjn gen-struct). */\n", FYXJN_VERSION);
    fyxjn_buf_puts(&out, "#include <stdbool.h>\n#include <stdint.h>\n#include \"fyxjn_map.h\"\n\n");
    if (decls.data) fyxjn_buf_puts(&out, decls.data);
    if (tables.data) fyxjn_buf_puts(&out, tables.data);
    fyxjn_buf_printf(&out,
                    "/* Usage:\n *   %s doc = {0};\n *   fyxjn_map_parse(json, %s_fields, FYXJN_FIELDS_COUNT(%s_fields), &doc, &err);\n"
                    " *   fyxjn_map_free(&doc, %s_fields, FYXJN_FIELDS_COUNT(%s_fields));\n */\n",
                    name, name, name, name, name);
    fyxjn_buf_free(&decls);
    fyxjn_buf_free(&tables);
    return fyxjn_buf_detach(&out, NULL);
}
