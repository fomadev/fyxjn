/*
 * FyxJn structured logging.
 *
 * Levels can be filtered at runtime (fyxjn_log_set_level) and stripped at
 * compile time: build with -DFYXJN_LOG_COMPILE_LEVEL=2 to remove TRACE and
 * DEBUG calls entirely from release binaries.
 */
#ifndef FYXJN_LOG_H
#define FYXJN_LOG_H

#include <stdbool.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FYXJN_LOG_TRACE = 0,
    FYXJN_LOG_DEBUG = 1,
    FYXJN_LOG_INFO  = 2,
    FYXJN_LOG_WARN  = 3,
    FYXJN_LOG_ERROR = 4,
    FYXJN_LOG_FATAL = 5,
    FYXJN_LOG_OFF   = 6
} fyxjn_log_level;

typedef void (*fyxjn_log_sink)(fyxjn_log_level level, const char* module,
                              const char* message, void* user);

void           fyxjn_log_set_level(fyxjn_log_level level);
fyxjn_log_level fyxjn_log_get_level(void);
void           fyxjn_log_set_json(bool enabled);     /* One JSON object per line */
void           fyxjn_log_set_stream(FILE* stream);   /* Default: stderr */
void           fyxjn_log_set_sink(fyxjn_log_sink sink, void* user); /* NULL restores stream output */
/* Per-thread correlation context added to every log line written by the
 * calling thread ("request_id" / "trace_id" fields in JSON mode). The strings
 * are copied (truncated to 64 bytes); pass NULL to clear a field. */
void           fyxjn_log_set_context(const char* request_id, const char* trace_id);
void           fyxjn_log_get_context(const char** request_id, const char** trace_id);
bool           fyxjn_log_level_parse(const char* name, fyxjn_log_level* out);
const char*    fyxjn_log_level_name(fyxjn_log_level level);

void fyxjn_log_write(fyxjn_log_level level, const char* module, const char* file, int line,
                    const char* fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 5, 6)))
#endif
    ;

#ifndef FYXJN_LOG_COMPILE_LEVEL
#define FYXJN_LOG_COMPILE_LEVEL 0
#endif

#define FYXJN_LOG(level, module, ...)                                              \
    do {                                                                          \
        if ((int)(level) >= FYXJN_LOG_COMPILE_LEVEL && (level) >= fyxjn_log_get_level()) \
            fyxjn_log_write((level), (module), __FILE__, __LINE__, __VA_ARGS__);  \
    } while (0)

#define FYXJN_TRACE(module, ...) FYXJN_LOG(FYXJN_LOG_TRACE, module, __VA_ARGS__)
#define FYXJN_DEBUG(module, ...) FYXJN_LOG(FYXJN_LOG_DEBUG, module, __VA_ARGS__)
#define FYXJN_INFO(module, ...)  FYXJN_LOG(FYXJN_LOG_INFO, module, __VA_ARGS__)
#define FYXJN_WARN(module, ...)  FYXJN_LOG(FYXJN_LOG_WARN, module, __VA_ARGS__)
#define FYXJN_ERROR(module, ...) FYXJN_LOG(FYXJN_LOG_ERROR, module, __VA_ARGS__)
#define FYXJN_FATAL(module, ...) FYXJN_LOG(FYXJN_LOG_FATAL, module, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif
