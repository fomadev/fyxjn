/*
 * Internal growable byte buffer used by the serializer, repair engine,
 * metrics exposition, OpenAPI generator and MessagePack encoder.
 */
#ifndef FYXJN_BUF_H
#define FYXJN_BUF_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char* data;
    size_t len;
    size_t cap;
    bool oom; /* Sticky out-of-memory flag: later writes become no-ops */
} fyxjn_buf;

void  fyxjn_buf_init(fyxjn_buf* b, size_t initial);
bool  fyxjn_buf_reserve(fyxjn_buf* b, size_t extra);
void  fyxjn_buf_putc(fyxjn_buf* b, char c);
void  fyxjn_buf_append(fyxjn_buf* b, const void* data, size_t n);
void  fyxjn_buf_puts(fyxjn_buf* b, const char* s);
void  fyxjn_buf_printf(fyxjn_buf* b, const char* fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
void  fyxjn_buf_json_string(fyxjn_buf* b, const char* s, bool escape_unicode);
void  fyxjn_buf_json_number(fyxjn_buf* b, double n);
char* fyxjn_buf_detach(fyxjn_buf* b, size_t* out_len); /* NUL-terminated, NULL on OOM */
void  fyxjn_buf_free(fyxjn_buf* b);

#endif
