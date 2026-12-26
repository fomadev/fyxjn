#include "../../include/fyxjn.h"
#include "../common/buf.h"

#include <string.h>

/* Linear-time serializer with full string escaping and round-trip numbers. */

typedef struct {
    fyxjn_buf* b;
    int indent;
    bool sort_keys;
    bool escape_unicode;
} sctx;

static void newline(sctx* s, int depth) {
    if (!s->indent) return;
    fyxjn_buf_putc(s->b, '\n');
    int n = depth * s->indent;
    if (!fyxjn_buf_reserve(s->b, (size_t)n)) return;
    memset(s->b->data + s->b->len, ' ', (size_t)n);
    s->b->len += (size_t)n;
    s->b->data[s->b->len] = '\0';
}

static int cmp_pairs(const void* a, const void* b) {
    const fyxjn_pair* pa = *(const fyxjn_pair* const*)a;
    const fyxjn_pair* pb = *(const fyxjn_pair* const*)b;
    return strcmp(pa->key, pb->key);
}

static void write_value(sctx* s, const fyxjn_value* v, int depth);

static void write_member(sctx* s, const fyxjn_pair* p, int depth) {
    newline(s, depth);
    fyxjn_buf_json_string(s->b, p->key, s->escape_unicode);
    if (s->indent) fyxjn_buf_append(s->b, ": ", 2);
    else fyxjn_buf_putc(s->b, ':');
    write_value(s, p->value, depth);
}

static void write_value(sctx* s, const fyxjn_value* v, int depth) {
    if (!v) { fyxjn_buf_append(s->b, "null", 4); return; }
    switch (v->type) {
        case FYXJN_NULL: fyxjn_buf_append(s->b, "null", 4); break;
        case FYXJN_BOOL:
            if (v->as.boolean) fyxjn_buf_append(s->b, "true", 4);
            else fyxjn_buf_append(s->b, "false", 5);
            break;
        case FYXJN_NUMBER: fyxjn_buf_json_number(s->b, v->as.number); break;
        case FYXJN_STRING: fyxjn_buf_json_string(s->b, v->as.string, s->escape_unicode); break;
        case FYXJN_ARRAY:
            if (v->as.array.count == 0) { fyxjn_buf_append(s->b, "[]", 2); break; }
            fyxjn_buf_putc(s->b, '[');
            for (int i = 0; i < v->as.array.count; i++) {
                if (i) fyxjn_buf_putc(s->b, ',');
                newline(s, depth + 1);
                write_value(s, v->as.array.items[i], depth + 1);
            }
            newline(s, depth);
            fyxjn_buf_putc(s->b, ']');
            break;
        case FYXJN_OBJECT: {
            if (v->as.object.count == 0 || !v->as.object.pairs) { fyxjn_buf_append(s->b, "{}", 2); break; }
            fyxjn_buf_putc(s->b, '{');
            const fyxjn_pair** sorted = NULL;
            int n = 0;
            if (s->sort_keys) {
                for (fyxjn_pair* p = v->as.object.pairs; p; p = p->next) n++;
                sorted = malloc(sizeof(fyxjn_pair*) * (size_t)n);
            }
            if (sorted) {
                int i = 0;
                for (fyxjn_pair* p = v->as.object.pairs; p; p = p->next) sorted[i++] = p;
                qsort(sorted, (size_t)n, sizeof(fyxjn_pair*), cmp_pairs);
                for (i = 0; i < n; i++) {
                    if (i) fyxjn_buf_putc(s->b, ',');
                    write_member(s, sorted[i], depth + 1);
                }
                free(sorted);
            } else {
                for (fyxjn_pair* p = v->as.object.pairs; p; p = p->next) {
                    if (p != v->as.object.pairs) fyxjn_buf_putc(s->b, ',');
                    write_member(s, p, depth + 1);
                }
            }
            newline(s, depth);
            fyxjn_buf_putc(s->b, '}');
            break;
        }
    }
}

char* fyxjn_serialize_ex(const fyxjn_value* v, const fyxjn_serialize_options* opts, size_t* out_len) {
    fyxjn_buf b;
    fyxjn_buf_init(&b, 256);
    sctx s;
    s.b = &b;
    s.indent = opts && opts->indent > 0 ? opts->indent : 0;
    s.sort_keys = opts ? opts->sort_keys : false;
    s.escape_unicode = opts ? opts->escape_unicode : false;
    write_value(&s, v, 0);
    return fyxjn_buf_detach(&b, out_len);
}

char* fyxjn_serialize(const fyxjn_value* v) { return fyxjn_serialize_ex(v, NULL, NULL); }

char* fyxjn_serialize_pretty(const fyxjn_value* v, int indent) {
    fyxjn_serialize_options o = {indent > 0 ? indent : 2, false, false};
    return fyxjn_serialize_ex(v, &o, NULL);
}
