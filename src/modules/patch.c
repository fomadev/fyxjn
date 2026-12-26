#include "../../include/fyxjn_patch.h"
#include "../common/buf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- JSON Pointer --- */

/* Reads the next reference token of `p` into `out` (unescaping ~0 and ~1). */
static const char* next_token(const char* p, char* out, size_t n, bool* ok) {
    size_t k = 0;
    *ok = true;
    while (*p && *p != '/') {
        char ch = *p++;
        if (ch == '~') {
            if (*p == '0') ch = '~';
            else if (*p == '1') ch = '/';
            else { *ok = false; return p; }
            p++;
        }
        if (k + 1 >= n) { *ok = false; return p; }
        out[k++] = ch;
    }
    out[k] = '\0';
    return p;
}

static bool parse_index(const char* tok, int count, bool allow_end, int* out) {
    if (allow_end && strcmp(tok, "-") == 0) { *out = count; return true; }
    if (!*tok || (tok[0] == '0' && tok[1])) return false;
    long v = 0;
    for (const char* p = tok; *p; p++) {
        if (*p < '0' || *p > '9') return false;
        v = v * 10 + (*p - '0');
        if (v > 0x7FFFFFFF) return false;
    }
    if (v > count || (!allow_end && v >= count)) return false;
    *out = (int)v;
    return true;
}

fyxjn_value* fyxjn_pointer_get(const fyxjn_value* root, const char* pointer) {
    if (!root || !pointer) return NULL;
    const fyxjn_value* cur = root;
    const char* p = pointer;
    if (!*p) return (fyxjn_value*)cur;
    size_t cap = strlen(pointer) + 1; /* A token is never longer than the pointer */
    char* tok = malloc(cap);
    if (!tok) return NULL;
    while (*p && cur) {
        if (*p != '/') { cur = NULL; break; }
        bool ok;
        p = next_token(p + 1, tok, cap, &ok);
        if (!ok) { cur = NULL; break; }
        if (cur->type == FYXJN_OBJECT) {
            cur = fyxjn_get_member(cur, tok);
        } else if (cur->type == FYXJN_ARRAY) {
            int idx;
            cur = parse_index(tok, cur->as.array.count, false, &idx) ? cur->as.array.items[idx] : NULL;
        } else {
            cur = NULL;
        }
    }
    free(tok);
    return (fyxjn_value*)cur;
}

/* Splits "/a/b/c" into the parent pointer target and the last token. */
static fyxjn_value* resolve_parent(fyxjn_value* root, const char* path, char* last, size_t n) {
    const char* slash = strrchr(path, '/');
    if (!slash) return NULL;
    size_t plen = (size_t)(slash - path);
    char* parent_ptr = malloc(plen + 1);
    if (!parent_ptr) return NULL;
    memcpy(parent_ptr, path, plen);
    parent_ptr[plen] = '\0';
    fyxjn_value* parent = fyxjn_pointer_get(root, parent_ptr);
    free(parent_ptr);
    bool ok;
    next_token(slash + 1, last, n, &ok);
    return ok ? parent : NULL;
}

/* --- JSON Patch application --- */

static bool op_add(fyxjn_value** doc, const char* path, fyxjn_value* val, fyxjn_error* err) {
    if (!*path) { fyxjn_free_value(*doc); *doc = val; return true; }
    size_t cap = strlen(path) + 1;
    char* last = malloc(cap);
    fyxjn_value* parent = last ? resolve_parent(*doc, path, last, cap) : NULL;
    bool done = false;
    if (!parent) {
        fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "add: parent of '%s' does not exist", path);
    } else if (parent->type == FYXJN_OBJECT) {
        done = fyxjn_object_set(parent, last, val);
        if (!done) fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL);
    } else if (parent->type == FYXJN_ARRAY) {
        int idx;
        done = parse_index(last, parent->as.array.count, true, &idx) && fyxjn_array_insert(parent, idx, val);
        if (!done) fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "add: invalid array index in '%s'", path);
    } else {
        fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "add: cannot add into '%s'", path);
    }
    free(last);
    if (!done) fyxjn_free_value(val);
    return done;
}

static fyxjn_value* op_detach(fyxjn_value* doc, const char* path, fyxjn_error* err, const char* opname) {
    size_t cap = strlen(path) + 1;
    char* last = *path ? malloc(cap) : NULL;
    fyxjn_value* parent = last ? resolve_parent(doc, path, last, cap) : NULL;
    fyxjn_value* out = NULL;
    if (parent && parent->type == FYXJN_OBJECT) {
        out = fyxjn_object_detach(parent, last);
    } else if (parent && parent->type == FYXJN_ARRAY) {
        int idx;
        if (parse_index(last, parent->as.array.count, false, &idx)) out = fyxjn_array_detach(parent, idx);
    }
    free(last);
    if (!out) fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "%s: path '%s' does not exist", opname, path);
    return out;
}

static bool apply_one(fyxjn_value** doc, const fyxjn_value* op, int index, fyxjn_error* err) {
    const char* name = fyxjn_get_string(op, "op");
    const char* path = fyxjn_get_string(op, "path");
    if (!name || !path || (*path && *path != '/')) {
        fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "operation %d: missing or invalid 'op'/'path'", index);
        return false;
    }
    const fyxjn_value* value = fyxjn_get_member(op, "value");
    const char* from = fyxjn_get_string(op, "from");

    if (strcmp(name, "add") == 0) {
        if (!value) { fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "operation %d: 'add' requires a value", index); return false; }
        return op_add(doc, path, fyxjn_clone(value), err);
    }
    if (strcmp(name, "remove") == 0) {
        fyxjn_value* v = op_detach(*doc, path, err, "remove");
        fyxjn_free_value(v);
        return v != NULL;
    }
    if (strcmp(name, "replace") == 0) {
        if (!value) { fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "operation %d: 'replace' requires a value", index); return false; }
        if (!fyxjn_pointer_get(*doc, path)) { fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "replace: path '%s' does not exist", path); return false; }
        if (*path) fyxjn_free_value(op_detach(*doc, path, err, "replace"));
        return op_add(doc, path, fyxjn_clone(value), err);
    }
    if (strcmp(name, "move") == 0 || strcmp(name, "copy") == 0) {
        bool move = name[0] == 'm';
        if (!from || (*from && *from != '/')) { fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "operation %d: '%s' requires 'from'", index, name); return false; }
        if (move && strcmp(from, path) == 0) return true;
        size_t flen = strlen(from);
        if (move && strncmp(path, from, flen) == 0 && path[flen] == '/') {
            fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "move: cannot move '%s' into its own child", from);
            return false;
        }
        fyxjn_value* v;
        if (move) {
            v = *from ? op_detach(*doc, from, err, "move") : NULL;
        } else {
            const fyxjn_value* src = fyxjn_pointer_get(*doc, from);
            v = src ? fyxjn_clone(src) : NULL;
            if (!v) fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "copy: path '%s' does not exist", from);
        }
        if (!v) return false;
        return op_add(doc, path, v, err);
    }
    if (strcmp(name, "test") == 0) {
        const fyxjn_value* cur = fyxjn_pointer_get(*doc, path);
        if (!value || !cur || !fyxjn_equals(cur, value)) {
            fyxjn_error_set(err, FYXJN_ERR_TEST_FAILED, "test: value at '%s' does not match", path);
            return false;
        }
        return true;
    }
    fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "operation %d: unknown op '%s'", index, name);
    return false;
}

bool fyxjn_patch_apply(fyxjn_value** doc, const fyxjn_value* patch, fyxjn_error* err) {
    fyxjn_error_clear(err);
    if (!doc || !*doc || !patch) { fyxjn_error_set(err, FYXJN_ERR_NULL_INPUT, NULL); return false; }
    if (patch->type != FYXJN_ARRAY) { fyxjn_error_set(err, FYXJN_ERR_PATCH_FAILED, "patch must be an array of operations"); return false; }
    fyxjn_value* work = fyxjn_clone(*doc); /* Atomicity: mutate a copy, swap on success */
    if (!work) { fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL); return false; }
    for (int i = 0; i < patch->as.array.count; i++) {
        if (!apply_one(&work, patch->as.array.items[i], i, err)) {
            fyxjn_free_value(work);
            return false;
        }
    }
    fyxjn_free_value(*doc);
    *doc = work;
    return true;
}

/* --- Diff --- */

static void push_token(fyxjn_buf* path, const char* tok) {
    fyxjn_buf_putc(path, '/');
    for (const char* p = tok; *p; p++) {
        if (*p == '~') fyxjn_buf_append(path, "~0", 2);
        else if (*p == '/') fyxjn_buf_append(path, "~1", 2);
        else fyxjn_buf_putc(path, *p);
    }
}

static void emit(fyxjn_value* ops, const char* op, const fyxjn_buf* path, const fyxjn_value* value) {
    fyxjn_value* o = fyxjn_new_object();
    if (!o) return;
    fyxjn_object_set_string(o, "op", op);
    fyxjn_object_set_string(o, "path", path->data ? path->data : "");
    if (value) fyxjn_object_set(o, "value", fyxjn_clone(value));
    fyxjn_array_push(ops, o);
}

static void diff_rec(fyxjn_value* ops, fyxjn_buf* path, const fyxjn_value* a, const fyxjn_value* b) {
    if (fyxjn_equals(a, b)) return;
    size_t mark = path->len;
    if (a->type == FYXJN_OBJECT && b->type == FYXJN_OBJECT) {
        for (fyxjn_pair* p = a->as.object.pairs; p; p = p->next) {
            if (!fyxjn_get_member(b, p->key)) {
                push_token(path, p->key);
                emit(ops, "remove", path, NULL);
                path->len = mark;
                if (path->data) path->data[mark] = '\0';
            }
        }
        for (fyxjn_pair* p = b->as.object.pairs; p; p = p->next) {
            const fyxjn_value* av = fyxjn_get_member(a, p->key);
            push_token(path, p->key);
            if (!av) emit(ops, "add", path, p->value);
            else diff_rec(ops, path, av, p->value);
            path->len = mark;
            if (path->data) path->data[mark] = '\0';
        }
        return;
    }
    if (a->type == FYXJN_ARRAY && b->type == FYXJN_ARRAY) {
        int na = a->as.array.count, nb = b->as.array.count;
        int common = na < nb ? na : nb;
        char idx[16];
        for (int i = 0; i < common; i++) {
            snprintf(idx, sizeof(idx), "%d", i);
            push_token(path, idx);
            diff_rec(ops, path, a->as.array.items[i], b->as.array.items[i]);
            path->len = mark;
            if (path->data) path->data[mark] = '\0';
        }
        for (int i = common; i < nb; i++) {
            snprintf(idx, sizeof(idx), "%d", i);
            push_token(path, idx);
            emit(ops, "add", path, b->as.array.items[i]);
            path->len = mark;
            if (path->data) path->data[mark] = '\0';
        }
        for (int i = na - 1; i >= common; i--) {
            snprintf(idx, sizeof(idx), "%d", i);
            push_token(path, idx);
            emit(ops, "remove", path, NULL);
            path->len = mark;
            if (path->data) path->data[mark] = '\0';
        }
        return;
    }
    emit(ops, "replace", path, b);
}

fyxjn_value* fyxjn_diff(const fyxjn_value* from, const fyxjn_value* to) {
    if (!from || !to) return NULL;
    fyxjn_value* ops = fyxjn_new_array();
    if (!ops) return NULL;
    fyxjn_buf path;
    fyxjn_buf_init(&path, 64);
    diff_rec(ops, &path, from, to);
    fyxjn_buf_free(&path);
    return ops;
}

/* --- Merge Patch --- */

fyxjn_value* fyxjn_merge_patch(fyxjn_value* target, const fyxjn_value* patch) {
    if (!patch) return target;
    if (patch->type != FYXJN_OBJECT) {
        fyxjn_free_value(target);
        return fyxjn_clone(patch);
    }
    if (!target || target->type != FYXJN_OBJECT) {
        fyxjn_free_value(target);
        target = fyxjn_new_object();
        if (!target) return NULL;
    }
    for (fyxjn_pair* p = patch->as.object.pairs; p; p = p->next) {
        if (p->value->type == FYXJN_NULL) {
            fyxjn_object_remove(target, p->key);
        } else {
            fyxjn_value* cur = fyxjn_object_detach(target, p->key);
            fyxjn_value* merged = fyxjn_merge_patch(cur, p->value);
            if (merged) fyxjn_object_set(target, p->key, merged);
        }
    }
    return target;
}

fyxjn_value* fyxjn_merge_diff(const fyxjn_value* from, const fyxjn_value* to) {
    if (!from || !to) return NULL;
    if (from->type != FYXJN_OBJECT || to->type != FYXJN_OBJECT) return fyxjn_clone(to);
    fyxjn_value* out = fyxjn_new_object();
    if (!out) return NULL;
    for (fyxjn_pair* p = from->as.object.pairs; p; p = p->next)
        if (!fyxjn_get_member(to, p->key)) fyxjn_object_set_null(out, p->key);
    for (fyxjn_pair* p = to->as.object.pairs; p; p = p->next) {
        const fyxjn_value* old = fyxjn_get_member(from, p->key);
        if (!old) {
            fyxjn_object_set(out, p->key, fyxjn_clone(p->value));
        } else if (!fyxjn_equals(old, p->value)) {
            if (old->type == FYXJN_OBJECT && p->value->type == FYXJN_OBJECT)
                fyxjn_object_set(out, p->key, fyxjn_merge_diff(old, p->value));
            else
                fyxjn_object_set(out, p->key, fyxjn_clone(p->value));
        }
    }
    return out;
}
