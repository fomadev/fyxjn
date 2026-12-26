#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include "thread.h"

#include <stdlib.h>
#include <time.h>

#if !defined(_WIN32)
#include <sys/time.h>
#include <unistd.h>
#endif

#if defined(FYXJN_NO_THREADS)

void fyxjn_mutex_init(fyxjn_mutex* m) { (void)m; }
void fyxjn_mutex_lock(fyxjn_mutex* m) { (void)m; }
void fyxjn_mutex_unlock(fyxjn_mutex* m) { (void)m; }
void fyxjn_mutex_destroy(fyxjn_mutex* m) { (void)m; }
void fyxjn_cond_init(fyxjn_cond* c) { (void)c; }
void fyxjn_cond_wait(fyxjn_cond* c, fyxjn_mutex* m) { (void)c; (void)m; }
bool fyxjn_cond_timedwait(fyxjn_cond* c, fyxjn_mutex* m, unsigned ms) { (void)c; (void)m; (void)ms; return false; }
void fyxjn_cond_signal(fyxjn_cond* c) { (void)c; }
void fyxjn_cond_broadcast(fyxjn_cond* c) { (void)c; }
void fyxjn_cond_destroy(fyxjn_cond* c) { (void)c; }
bool fyxjn_thread_create(fyxjn_thread* t, fyxjn_thread_fn fn, void* arg) { (void)t; (void)fn; (void)arg; return false; }
void fyxjn_thread_join(fyxjn_thread t) { (void)t; }

#elif defined(_WIN32)

void fyxjn_mutex_init(fyxjn_mutex* m) { InitializeSRWLock(m); }
void fyxjn_mutex_lock(fyxjn_mutex* m) { AcquireSRWLockExclusive(m); }
void fyxjn_mutex_unlock(fyxjn_mutex* m) { ReleaseSRWLockExclusive(m); }
void fyxjn_mutex_destroy(fyxjn_mutex* m) { (void)m; }

void fyxjn_cond_init(fyxjn_cond* c) { InitializeConditionVariable(c); }
void fyxjn_cond_wait(fyxjn_cond* c, fyxjn_mutex* m) { SleepConditionVariableSRW(c, m, INFINITE, 0); }
bool fyxjn_cond_timedwait(fyxjn_cond* c, fyxjn_mutex* m, unsigned ms) {
    return SleepConditionVariableSRW(c, m, ms, 0) != 0;
}
void fyxjn_cond_signal(fyxjn_cond* c) { WakeConditionVariable(c); }
void fyxjn_cond_broadcast(fyxjn_cond* c) { WakeAllConditionVariable(c); }
void fyxjn_cond_destroy(fyxjn_cond* c) { (void)c; }

typedef struct { fyxjn_thread_fn fn; void* arg; } win_thread_start;

static DWORD WINAPI win_thread_entry(LPVOID p) {
    win_thread_start s = *(win_thread_start*)p;
    free(p);
    s.fn(s.arg);
    return 0;
}

bool fyxjn_thread_create(fyxjn_thread* t, fyxjn_thread_fn fn, void* arg) {
    win_thread_start* s = malloc(sizeof(*s));
    if (!s) return false;
    s->fn = fn; s->arg = arg;
    *t = CreateThread(NULL, 0, win_thread_entry, s, 0, NULL);
    if (*t == NULL) { free(s); return false; }
    return true;
}

void fyxjn_thread_join(fyxjn_thread t) {
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

#else

void fyxjn_mutex_init(fyxjn_mutex* m) { pthread_mutex_init(m, NULL); }
void fyxjn_mutex_lock(fyxjn_mutex* m) { pthread_mutex_lock(m); }
void fyxjn_mutex_unlock(fyxjn_mutex* m) { pthread_mutex_unlock(m); }
void fyxjn_mutex_destroy(fyxjn_mutex* m) { pthread_mutex_destroy(m); }

void fyxjn_cond_init(fyxjn_cond* c) { pthread_cond_init(c, NULL); }
void fyxjn_cond_wait(fyxjn_cond* c, fyxjn_mutex* m) { pthread_cond_wait(c, m); }
bool fyxjn_cond_timedwait(fyxjn_cond* c, fyxjn_mutex* m, unsigned ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(c, m, &ts) == 0;
}
void fyxjn_cond_signal(fyxjn_cond* c) { pthread_cond_signal(c); }
void fyxjn_cond_broadcast(fyxjn_cond* c) { pthread_cond_broadcast(c); }
void fyxjn_cond_destroy(fyxjn_cond* c) { pthread_cond_destroy(c); }

bool fyxjn_thread_create(fyxjn_thread* t, fyxjn_thread_fn fn, void* arg) {
    return pthread_create(t, NULL, fn, arg) == 0;
}
void fyxjn_thread_join(fyxjn_thread t) { pthread_join(t, NULL); }

#endif

/* --- Clock & system helpers (available in every build) --- */

int fyxjn_cpu_count(void) {
#if defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 1;
#elif defined(_SC_NPROCESSORS_ONLN)
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#else
    return 1;
#endif
}

uint64_t fyxjn_now_ns(void) {
#if defined(_WIN32)
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (uint64_t)((double)now.QuadPart * 1e9 / (double)freq.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}

uint64_t fyxjn_now_ms(void) { return fyxjn_now_ns() / 1000000ULL; }

uint64_t fyxjn_wall_ms(void) {
#if defined(_WIN32)
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ULL) / 10000ULL;
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)tv.tv_usec / 1000ULL;
#endif
}

void fyxjn_sleep_ms(unsigned ms) {
#if defined(_WIN32)
    Sleep(ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}
