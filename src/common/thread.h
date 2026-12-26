/*
 * Internal portable threading primitives (POSIX threads / Win32).
 * Build with -DFYXJN_NO_THREADS (e.g. WebAssembly) to turn them into no-ops.
 */
#ifndef FYXJN_THREAD_H
#define FYXJN_THREAD_H

#include <stdbool.h>
#include <stdint.h>

#if defined(FYXJN_NO_THREADS)

typedef int fyxjn_mutex;
typedef int fyxjn_cond;
typedef int fyxjn_thread;
#define FYXJN_MUTEX_INITIALIZER 0

#elif defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef SRWLOCK fyxjn_mutex;
typedef CONDITION_VARIABLE fyxjn_cond;
typedef HANDLE fyxjn_thread;
#define FYXJN_MUTEX_INITIALIZER SRWLOCK_INIT

#else

#include <pthread.h>
typedef pthread_mutex_t fyxjn_mutex;
typedef pthread_cond_t fyxjn_cond;
typedef pthread_t fyxjn_thread;
#define FYXJN_MUTEX_INITIALIZER PTHREAD_MUTEX_INITIALIZER

#endif

typedef void* (*fyxjn_thread_fn)(void* arg);

void fyxjn_mutex_init(fyxjn_mutex* m);
void fyxjn_mutex_lock(fyxjn_mutex* m);
void fyxjn_mutex_unlock(fyxjn_mutex* m);
void fyxjn_mutex_destroy(fyxjn_mutex* m);

void fyxjn_cond_init(fyxjn_cond* c);
void fyxjn_cond_wait(fyxjn_cond* c, fyxjn_mutex* m);
bool fyxjn_cond_timedwait(fyxjn_cond* c, fyxjn_mutex* m, unsigned ms); /* false on timeout */
void fyxjn_cond_signal(fyxjn_cond* c);
void fyxjn_cond_broadcast(fyxjn_cond* c);
void fyxjn_cond_destroy(fyxjn_cond* c);

bool fyxjn_thread_create(fyxjn_thread* t, fyxjn_thread_fn fn, void* arg);
void fyxjn_thread_join(fyxjn_thread t);

int      fyxjn_cpu_count(void);
uint64_t fyxjn_now_ms(void);  /* Monotonic milliseconds */
uint64_t fyxjn_now_ns(void);  /* Monotonic nanoseconds */
uint64_t fyxjn_wall_ms(void); /* Unix epoch milliseconds */
void     fyxjn_sleep_ms(unsigned ms);

#endif
