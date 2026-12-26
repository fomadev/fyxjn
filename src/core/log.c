#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "../../include/fyxjn_log.h"
#include "../common/buf.h"
#include "../common/thread.h"

#include <stdarg.h>
#include <string.h>
#include <time.h>

static volatile fyxjn_log_level g_level = FYXJN_LOG_INFO;
static bool g_json = false;
static FILE* g_stream = NULL;
static fyxjn_log_sink g_sink = NULL;
static void* g_sink_user = NULL;
static fyxjn_mutex g_lock = FYXJN_MUTEX_INITIALIZER;

#if defined(FYXJN_NO_THREADS)
#define FYXJN_TLS
#elif defined(_MSC_VER)
#define FYXJN_TLS __declspec(thread)
#else
#define FYXJN_TLS _Thread_local
#endif

static FYXJN_TLS char t_request_id[65];
static FYXJN_TLS char t_trace_id[65];

static void copy_ctx(char* dst, const char* src) {
    size_t n = 0;
    if (src)
        for (; src[n] && n < 64; n++) dst[n] = src[n];
    dst[n] = '\0';
}

void fyxjn_log_set_context(const char* request_id, const char* trace_id) {
    copy_ctx(t_request_id, request_id);
    copy_ctx(t_trace_id, trace_id);
}

void fyxjn_log_get_context(const char** request_id, const char** trace_id) {
    if (request_id) *request_id = t_request_id[0] ? t_request_id : NULL;
    if (trace_id) *trace_id = t_trace_id[0] ? t_trace_id : NULL;
}

static const char* level_names[] = {"TRACE", "DEBUG", "INFO", "WARN", "ERROR", "FATAL", "OFF"};

void fyxjn_log_set_level(fyxjn_log_level level) { g_level = level; }
fyxjn_log_level fyxjn_log_get_level(void) { return g_level; }
void fyxjn_log_set_json(bool enabled) { g_json = enabled; }
void fyxjn_log_set_stream(FILE* stream) { g_stream = stream; }

void fyxjn_log_set_sink(fyxjn_log_sink sink, void* user) {
    fyxjn_mutex_lock(&g_lock);
    g_sink = sink;
    g_sink_user = user;
    fyxjn_mutex_unlock(&g_lock);
}

const char* fyxjn_log_level_name(fyxjn_log_level level) {
    if ((int)level < 0 || level > FYXJN_LOG_OFF) return "UNKNOWN";
    return level_names[level];
}

bool fyxjn_log_level_parse(const char* name, fyxjn_log_level* out) {
    if (!name) return false;
    for (int i = 0; i <= FYXJN_LOG_OFF; i++) {
        const char* a = name;
        const char* b = level_names[i];
        while (*a && *b && ((*a | 0x20) == (*b | 0x20))) { a++; b++; }
        if (!*a && !*b) { *out = (fyxjn_log_level)i; return true; }
    }
    if (strcmp(name, "warning") == 0) { *out = FYXJN_LOG_WARN; return true; }
    return false;
}

static void format_time(char* out, size_t n) {
    uint64_t ms = fyxjn_wall_ms();
    time_t secs = (time_t)(ms / 1000);
    struct tm tmv;
#if defined(_WIN32)
    gmtime_s(&tmv, &secs);
#else
    gmtime_r(&secs, &tmv);
#endif
    size_t k = strftime(out, n, "%Y-%m-%dT%H:%M:%S", &tmv);
    snprintf(out + k, n - k, ".%03uZ", (unsigned)(ms % 1000));
}

void fyxjn_log_write(fyxjn_log_level level, const char* module, const char* file, int line,
                    const char* fmt, ...) {
    if (level < g_level || level >= FYXJN_LOG_OFF) return;
    char message[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(message, sizeof(message), fmt, ap);
    va_end(ap);
    if (!module) module = "fyxjn";

    fyxjn_mutex_lock(&g_lock);
    if (g_sink) {
        g_sink(level, module, message, g_sink_user);
        fyxjn_mutex_unlock(&g_lock);
        return;
    }
    char ts[40];
    format_time(ts, sizeof(ts));
    FILE* out = g_stream ? g_stream : stderr;
    const char* base = file;
    if (file) {
        for (const char* p = file; *p; p++)
            if (*p == '/' || *p == '\\') base = p + 1;
    }
    if (g_json) {
        fyxjn_buf b;
        fyxjn_buf_init(&b, 256);
        fyxjn_buf_printf(&b, "{\"ts\":\"%s\",\"level\":\"%s\",\"module\":", ts, level_names[level]);
        fyxjn_buf_json_string(&b, module, false);
        fyxjn_buf_puts(&b, ",\"msg\":");
        fyxjn_buf_json_string(&b, message, false);
        if (t_request_id[0]) { fyxjn_buf_puts(&b, ",\"request_id\":"); fyxjn_buf_json_string(&b, t_request_id, false); }
        if (t_trace_id[0]) { fyxjn_buf_puts(&b, ",\"trace_id\":"); fyxjn_buf_json_string(&b, t_trace_id, false); }
        if (base) fyxjn_buf_printf(&b, ",\"src\":\"%s:%d\"", base, line);
        fyxjn_buf_putc(&b, '}');
        if (b.data) fprintf(out, "%s\n", b.data);
        fyxjn_buf_free(&b);
    } else if (level >= FYXJN_LOG_WARN && base) {
        fprintf(out, "%s %-5s [%s] %s (%s:%d)\n", ts, level_names[level], module, message, base, line);
    } else {
        fprintf(out, "%s %-5s [%s] %s\n", ts, level_names[level], module, message);
    }
    fflush(out);
    fyxjn_mutex_unlock(&g_lock);
}
