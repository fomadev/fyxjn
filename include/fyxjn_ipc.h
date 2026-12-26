/*
 * Inter-process communication between FyxJn services on the same machine,
 * without the TCP stack:
 *
 * - Unix domain sockets (Linux, macOS, Windows 10 1803+) carrying
 *   length-prefixed frames, with JSON helpers.
 * - Shared memory ring buffer (single producer / single consumer, lock-free)
 *   for the lowest possible latency.
 */
#ifndef FYXJN_IPC_H
#define FYXJN_IPC_H

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- Unix domain sockets --- */

typedef struct fyxjn_ipc fyxjn_ipc;

fyxjn_ipc* fyxjn_ipc_listen(const char* path, fyxjn_error* err);
fyxjn_ipc* fyxjn_ipc_accept(fyxjn_ipc* listener, int timeout_ms, fyxjn_error* err); /* -1 = wait forever */
fyxjn_ipc* fyxjn_ipc_connect(const char* path, fyxjn_error* err);
bool      fyxjn_ipc_send(fyxjn_ipc* ch, const void* data, size_t len, fyxjn_error* err);
void*     fyxjn_ipc_recv(fyxjn_ipc* ch, size_t* len, int timeout_ms, fyxjn_error* err); /* Caller frees */
bool        fyxjn_ipc_send_json(fyxjn_ipc* ch, const fyxjn_value* v, fyxjn_error* err);
fyxjn_value* fyxjn_ipc_recv_json(fyxjn_ipc* ch, int timeout_ms, fyxjn_error* err);
void      fyxjn_ipc_close(fyxjn_ipc* ch);

/* --- Shared memory ring buffer --- */

typedef struct fyxjn_shm fyxjn_shm;

fyxjn_shm* fyxjn_shm_create(const char* name, size_t capacity, fyxjn_error* err); /* Producer side, owns the segment */
fyxjn_shm* fyxjn_shm_open(const char* name, fyxjn_error* err);                    /* Consumer side */
bool      fyxjn_shm_write(fyxjn_shm* shm, const void* msg, size_t len);          /* false when full */
void*     fyxjn_shm_read(fyxjn_shm* shm, size_t* len);                           /* NULL when empty */
size_t    fyxjn_shm_capacity(const fyxjn_shm* shm);
void      fyxjn_shm_close(fyxjn_shm* shm); /* The creator also unlinks the segment */

#ifdef __cplusplus
}
#endif

#endif
