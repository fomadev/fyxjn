#include "../../include/fyxjn.h"
#include "internal.h"

#include <string.h>

/* --- String helpers --- */

char* fyxjn_strndup(const char* s, size_t len) {
    char* d = malloc(len + 1);
    if (!d) return NULL;
    if (len) memcpy(d, s, len); /* s may be NULL when len is 0 */
    d[len] = '\0';
    return d;
}

char* fyxjn_strdup(const char* s) { return s ? fyxjn_strndup(s, strlen(s)) : NULL; }

/* --- Builder API --- */

static fyxjn_value* new_value(fyxjn_type type) {
    fyxjn_value* v = calloc(1, sizeof(fyxjn_value));
    if (v) v->type = type;
    return v;
}

fyxjn_value* fyxjn_new_null(void) { return new_value(FYXJN_NULL); }

fyxjn_value* fyxjn_new_bool(bool b) {
    fyxjn_value* v = new_value(FYXJN_BOOL);
    if (v) v->as.boolean = b;
    return v;
}

fyxjn_value* fyxjn_new_number(double n) {
    fyxjn_value* v = new_value(FYXJN_NUMBER);
    if (v) v->as.number = n;
    return v;
}

fyxjn_value* fyxjn_new_stringn(const char* s, size_t len) {
    fyxjn_value* v = new_value(FYXJN_STRING);
    if (!v) return NULL;
    v->as.string = fyxjn_strndup(s ? s : "", s ? len : 0);
    if (!v->as.string) { free(v); return NULL; }
    return v;
}

fyxjn_value* fyxjn_new_string(const char* s) { return fyxjn_new_stringn(s, s ? strlen(s) : 0); }
fyxjn_value* fyxjn_new_array(void) { return new_value(FYXJN_ARRAY); }
fyxjn_value* fyxjn_new_object(void) { return new_value(FYXJN_OBJECT); }

static bool array_grow(fyxjn_value* arr) {
    if (arr->as.array.count < arr->as.array.capacity) return true;
    int ncap = arr->as.array.capacity ? arr->as.array.capacity * 2 : 4;
    fyxjn_value** items = realloc(arr->as.array.items, sizeof(fyxjn_value*) * (size_t)ncap);
    if (!items) return false;
    arr->as.array.items = items;
    arr->as.array.capacity = ncap;
    return true;
}

bool fyxjn_array_push(fyxjn_value* arr, fyxjn_value* item) {
    if (!arr || !item || arr->type != FYXJN_ARRAY || (arr->flags & FYXJN_VFLAG_ARENA)) return false;
    if (!array_grow(arr)) return false;
    arr->as.array.items[arr->as.array.count++] = item;
    return true;
}

bool fyxjn_array_insert(fyxjn_value* arr, int index, fyxjn_value* item) {
    if (!arr || !item || arr->type != FYXJN_ARRAY || (arr->flags & FYXJN_VFLAG_ARENA)) return false;
    if (index < 0 || index > arr->as.array.count) return false;
    if (!array_grow(arr)) return false;
    memmove(&arr->as.array.items[index + 1], &arr->as.array.items[index],
            sizeof(fyxjn_value*) * (size_t)(arr->as.array.count - index));
    arr->as.array.items[index] = item;
    arr->as.array.count++;
    return true;
}

fyxjn_value* fyxjn_array_get(const fyxjn_value* arr, int index) {
    if (!arr || arr->type != FYXJN_ARRAY) return NULL;
    if (index < 0) index += arr->as.array.count;
    if (index < 0 || index >= arr->as.array.count) return NULL;
    return arr->as.array.items[index];
}

fyxjn_value* fyxjn_array_detach(fyxjn_value* arr, int index) {
    if (!arr || arr->type != FYXJN_ARRAY || (arr->flags & FYXJN_VFLAG_ARENA)) return NULL;
    if (index < 0 || index >= arr->as.array.count) return NULL;
    fyxjn_value* item = arr->as.array.items[index];
    memmove(&arr->as.array.items[index], &arr->as.array.items[index + 1],
            sizeof(fyxjn_value*) * (size_t)(arr->as.array.count - index - 1));
    arr->as.array.count--;
    return item;
}

bool fyxjn_array_remove(fyxjn_value* arr, int index) {
    fyxjn_value* item = fyxjn_array_detach(arr, index);
    if (!item) return false;
    fyxjn_free_value(item);
    return true;
}

bool fyxjn_object_set(fyxjn_value* obj, const char* key, fyxjn_value* val) {
    if (!obj || !key || !val || obj->type != FYXJN_OBJECT || (obj->flags & FYXJN_VFLAG_ARENA)) return false;
    fyxjn_pair* last = NULL;
    for (fyxjn_pair* p = obj->as.object.pairs; p; p = p->next) {
        if (strcmp(p->key, key) == 0) {
            if (p->value != val) fyxjn_free_value(p->value);
            p->value = val;
            return true;
        }
        last = p;
    }
    fyxjn_pair* pair = malloc(sizeof(fyxjn_pair));
    if (!pair) return false;
    pair->key = fyxjn_strdup(key);
    if (!pair->key) { free(pair); return false; }
    pair->value = val;
    pair->next = NULL;
    if (last) last->next = pair;
    else obj->as.object.pairs = pair;
    obj->as.object.count++;
    return true;
}

fyxjn_value* fyxjn_object_detach(fyxjn_value* obj, const char* key) {
    if (!obj || !key || obj->type != FYXJN_OBJECT || (obj->flags & FYXJN_VFLAG_ARENA)) return NULL;
    fyxjn_pair* prev = NULL;
    for (fyxjn_pair* p = obj->as.object.pairs; p; prev = p, p = p->next) {
        if (strcmp(p->key, key) == 0) {
            if (prev) prev->next = p->next;
            else obj->as.object.pairs = p->next;
            fyxjn_value* v = p->value;
            free(p->key);
            free(p);
            obj->as.object.count--;
            return v;
        }
    }
    return NULL;
}

bool fyxjn_object_remove(fyxjn_value* obj, const char* key) {
    fyxjn_value* v = fyxjn_object_detach(obj, key);
    if (!v) return false;
    fyxjn_free_value(v);
    return true;
}

static bool set_owned(fyxjn_value* obj, const char* key, fyxjn_value* v) {
    if (!v) return false;
    if (!fyxjn_object_set(obj, key, v)) { fyxjn_free_value(v); return false; }
    return true;
}

bool fyxjn_object_set_string(fyxjn_value* obj, const char* key, const char* s) { return set_owned(obj, key, fyxjn_new_string(s)); }
bool fyxjn_object_set_number(fyxjn_value* obj, const char* key, double n) { return set_owned(obj, key, fyxjn_new_number(n)); }
bool fyxjn_object_set_bool(fyxjn_value* obj, const char* key, bool b) { return set_owned(obj, key, fyxjn_new_bool(b)); }
bool fyxjn_object_set_null(fyxjn_value* obj, const char* key) { return set_owned(obj, key, fyxjn_new_null()); }

/* --- Deep copy & comparison --- */

fyxjn_value* fyxjn_clone(const fyxjn_value* v) {
    if (!v) return NULL;
    switch (v->type) {
        case FYXJN_NULL: return fyxjn_new_null();
        case FYXJN_BOOL: return fyxjn_new_bool(v->as.boolean);
        case FYXJN_NUMBER: return fyxjn_new_number(v->as.number);
        case FYXJN_STRING: return fyxjn_new_string(v->as.string);
        case FYXJN_ARRAY: {
            fyxjn_value* a = fyxjn_new_array();
            if (!a) return NULL;
            int n = v->as.array.count;
            if (n > 0) {
                a->as.array.items = malloc(sizeof(fyxjn_value*) * (size_t)fyxjn_array_capacity_for(n));
                if (!a->as.array.items) { free(a); return NULL; }
                a->as.array.capacity = fyxjn_array_capacity_for(n);
            }
            for (int i = 0; i < n; i++) {
                fyxjn_value* c = fyxjn_clone(v->as.array.items[i]);
                if (!c) { fyxjn_free_value(a); return NULL; }
                a->as.array.items[a->as.array.count++] = c;
            }
            return a;
        }
        case FYXJN_OBJECT: {
            fyxjn_value* o = fyxjn_new_object();
            if (!o) return NULL;
            fyxjn_pair* last = NULL;
            for (fyxjn_pair* p = v->as.object.pairs; p; p = p->next) {
                fyxjn_pair* np = malloc(sizeof(fyxjn_pair));
                if (!np) { fyxjn_free_value(o); return NULL; }
                np->key = fyxjn_strdup(p->key);
                np->value = fyxjn_clone(p->value);
                np->next = NULL;
                if (!np->key || !np->value) {
                    free(np->key);
                    fyxjn_free_value(np->value);
                    free(np);
                    fyxjn_free_value(o);
                    return NULL;
                }
                if (last) last->next = np;
                else o->as.object.pairs = np;
                last = np;
                o->as.object.count++;
            }
            return o;
        }
    }
    return NULL;
}

bool fyxjn_equals(const fyxjn_value* a, const fyxjn_value* b) {
    if (a == b) return true;
    if (!a || !b || a->type != b->type) return false;
    switch (a->type) {
        case FYXJN_NULL: return true;
        case FYXJN_BOOL: return a->as.boolean == b->as.boolean;
        case FYXJN_NUMBER: return a->as.number == b->as.number;
        case FYXJN_STRING: return strcmp(a->as.string, b->as.string) == 0;
        case FYXJN_ARRAY:
            if (a->as.array.count != b->as.array.count) return false;
            for (int i = 0; i < a->as.array.count; i++)
                if (!fyxjn_equals(a->as.array.items[i], b->as.array.items[i])) return false;
            return true;
        case FYXJN_OBJECT:
            if (a->as.object.count != b->as.object.count) return false;
            for (fyxjn_pair* p = a->as.object.pairs; p; p = p->next) {
                fyxjn_value* other = fyxjn_get_member(b, p->key);
                if (!other || !fyxjn_equals(p->value, other)) return false;
            }
            return true;
    }
    return false;
}

int fyxjn_size(const fyxjn_value* v) {
    if (!v) return 0;
    switch (v->type) {
        case FYXJN_ARRAY: return v->as.array.count;
        case FYXJN_OBJECT: return v->as.object.count;
        case FYXJN_STRING: return (int)strlen(v->as.string);
        default: return 0;
    }
}

const char* fyxjn_type_name(fyxjn_type type) {
    switch (type) {
        case FYXJN_NULL: return "null";
        case FYXJN_BOOL: return "boolean";
        case FYXJN_NUMBER: return "number";
        case FYXJN_STRING: return "string";
        case FYXJN_ARRAY: return "array";
        case FYXJN_OBJECT: return "object";
    }
    return "unknown";
}

/* --- Cleanup --- */

void fyxjn_free_value(fyxjn_value* v) {
    if (!v || (v->flags & FYXJN_VFLAG_ARENA)) return; /* Arena values are released with the arena */
    switch (v->type) {
        case FYXJN_STRING: free(v->as.string); break;
        case FYXJN_ARRAY:
            for (int i = 0; i < v->as.array.count; i++) fyxjn_free_value(v->as.array.items[i]);
            free(v->as.array.items);
            break;
        case FYXJN_OBJECT: {
            fyxjn_pair* p = v->as.object.pairs;
            while (p) {
                fyxjn_pair* n = p->next;
                free(p->key);
                fyxjn_free_value(p->value);
                free(p);
                p = n;
            }
            break;
        }
        default: break;
    }
    free(v);
}

void fyxjn_result_free(fyxjn_result* r) {
    if (!r) return;
    fyxjn_free_value(r->root);
    r->root = NULL;
}

/* --- Getter API --- */

fyxjn_value* fyxjn_get_member(const fyxjn_value* obj, const char* key) {
    if (!obj || !key || obj->type != FYXJN_OBJECT) return NULL;
    for (fyxjn_pair* p = obj->as.object.pairs; p; p = p->next)
        if (strcmp(p->key, key) == 0) return p->value;
    return NULL;
}

const char* fyxjn_get_string(const fyxjn_value* obj, const char* key) {
    fyxjn_value* m = fyxjn_get_member(obj, key);
    return (m && m->type == FYXJN_STRING) ? m->as.string : NULL;
}

double fyxjn_get_number(const fyxjn_value* obj, const char* key) {
    fyxjn_value* m = fyxjn_get_member(obj, key);
    return (m && m->type == FYXJN_NUMBER) ? m->as.number : 0.0;
}

int64_t fyxjn_get_int(const fyxjn_value* obj, const char* key) {
    fyxjn_value* m = fyxjn_get_member(obj, key);
    if (!m || m->type != FYXJN_NUMBER) return 0;
    double d = m->as.number;
    if (d >= 9.2233720368547758e18) return INT64_MAX;
    if (d <= -9.2233720368547758e18) return INT64_MIN;
    return (int64_t)d;
}

bool fyxjn_get_bool(const fyxjn_value* obj, const char* key) {
    fyxjn_value* m = fyxjn_get_member(obj, key);
    return (m && m->type == FYXJN_BOOL) ? m->as.boolean : false;
}

/* --- Dot-path access --- */

fyxjn_value* fyxjn_get_path(const fyxjn_value* root, const char* path) {
    if (!root || !path) return NULL;
    const fyxjn_value* cur = root;
    const char* p = path;
    if (p[0] == '$') p++;
    if (p[0] == '.') p++;
    char key[256];
    while (*p && cur) {
        if (*p == '[') {
            p++;
            bool neg = false;
            if (*p == '-') { neg = true; p++; }
            if (*p < '0' || *p > '9') return NULL;
            long idx = 0;
            while (*p >= '0' && *p <= '9') {
                idx = idx * 10 + (*p++ - '0');
                if (idx > 0x7FFFFFFF) return NULL;
            }
            if (*p != ']') return NULL;
            p++;
            cur = fyxjn_array_get(cur, neg ? (int)-idx : (int)idx);
        } else {
            size_t n = 0;
            while (*p && *p != '.' && *p != '[') {
                if (n + 1 >= sizeof(key)) return NULL;
                key[n++] = *p++;
            }
            key[n] = '\0';
            cur = fyxjn_get_member(cur, key);
        }
        if (*p == '.') p++;
    }
    return (fyxjn_value*)cur;
}

const char* fyxjn_path_string(const fyxjn_value* root, const char* path, const char* fallback) {
    fyxjn_value* v = fyxjn_get_path(root, path);
    return (v && v->type == FYXJN_STRING) ? v->as.string : fallback;
}

double fyxjn_path_number(const fyxjn_value* root, const char* path, double fallback) {
    fyxjn_value* v = fyxjn_get_path(root, path);
    return (v && v->type == FYXJN_NUMBER) ? v->as.number : fallback;
}

bool fyxjn_path_bool(const fyxjn_value* root, const char* path, bool fallback) {
    fyxjn_value* v = fyxjn_get_path(root, path);
    return (v && v->type == FYXJN_BOOL) ? v->as.boolean : fallback;
}
