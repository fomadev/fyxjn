/*
 * Embedded in-memory key-value store (a mini-Redis inside the engine).
 *
 * Thread-safe hash table of JSON values with per-key TTL, atomic counters,
 * prefix listing and JSON snapshots on disk for persistence. Keeps session
 * tokens, caches and configuration without any external database.
 *
 * Durability: a write-ahead log (WAL) records every mutation as one JSON line
 * before the call returns. On restart, load the last snapshot, then open the
 * WAL: it replays what happened since. A torn last line (crash during a write)
 * is detected and discarded. fyxjn_kv_checkpoint() writes a fresh snapshot and
 * empties the log. Every logged operation is idempotent (increments are
 * logged as their resulting value), so replaying after a crash between the
 * snapshot and the truncation is safe.
 */
#ifndef FYXJN_KV_H
#define FYXJN_KV_H

#include <stdint.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fyxjn_kv fyxjn_kv;

typedef struct {
    size_t keys;
    uint64_t hits;
    uint64_t misses;
    uint64_t expired;
    uint64_t sets;
} fyxjn_kv_stats;

fyxjn_kv*    fyxjn_kv_create(size_t initial_capacity);
void        fyxjn_kv_destroy(fyxjn_kv* kv);

bool        fyxjn_kv_set(fyxjn_kv* kv, const char* key, const fyxjn_value* value, uint64_t ttl_ms); /* Copies; ttl 0 = forever */
fyxjn_value* fyxjn_kv_get(fyxjn_kv* kv, const char* key); /* Copy (caller frees) or NULL */
bool        fyxjn_kv_del(fyxjn_kv* kv, const char* key);
bool        fyxjn_kv_exists(fyxjn_kv* kv, const char* key);
bool        fyxjn_kv_incr(fyxjn_kv* kv, const char* key, double delta, double* result); /* Creates at 0 */
bool        fyxjn_kv_expire(fyxjn_kv* kv, const char* key, uint64_t ttl_ms);
int64_t     fyxjn_kv_ttl(fyxjn_kv* kv, const char* key); /* ms left, -1 no TTL, -2 missing */
size_t      fyxjn_kv_count(fyxjn_kv* kv);
fyxjn_value* fyxjn_kv_keys(fyxjn_kv* kv, const char* prefix); /* Array of key strings */
size_t      fyxjn_kv_sweep(fyxjn_kv* kv);                    /* Removes expired keys */
void        fyxjn_kv_clear(fyxjn_kv* kv);
void        fyxjn_kv_stats_get(fyxjn_kv* kv, fyxjn_kv_stats* out);

/* Persistence: {"key": {"value": ..., "ttl_ms": N}, ...} */
bool fyxjn_kv_save(fyxjn_kv* kv, const char* path, fyxjn_error* err);
bool fyxjn_kv_load(fyxjn_kv* kv, const char* path, fyxjn_error* err);

/* Write-ahead log: replays `path` if it exists, then appends every mutation.
 * sync = true calls fsync after each record (slower, survives power loss);
 * false flushes to the OS only (survives a process crash). */
bool fyxjn_kv_wal_open(fyxjn_kv* kv, const char* path, bool sync, fyxjn_error* err);
void fyxjn_kv_wal_close(fyxjn_kv* kv);
size_t fyxjn_kv_wal_replayed(const fyxjn_kv* kv); /* Records applied by the last fyxjn_kv_wal_open */
/* Saves a snapshot to `snapshot_path` and truncates the WAL, atomically with
 * respect to other KV operations. */
bool fyxjn_kv_checkpoint(fyxjn_kv* kv, const char* snapshot_path, fyxjn_error* err);

#ifdef __cplusplus
}
#endif

#endif
